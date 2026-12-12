// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <set>

#include <limits>
#include <optional>
#include <bit>
#include <chrono>
#include "common/container/unordered_map.h"
#include <boost/container/small_vector.hpp>

#include "common/alignment.h"
#include "common/log_budget.h"
#include "common/settings.h"
#include "core/policy_registry.h"
#include "core/read_trap_pages.h"
#include "common/slot_vector.h"
#include "video_core/control/channel_state.h"
#include "video_core/dirty_flags.h"
#include "video_core/draw_sides.h"
#include "video_core/draw_split.h"
#include "video_core/lot_census.h"
#include "video_core/download_staging.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/render_view.h"
#include "video_core/guest_memory.h"
#include "video_core/host1x/gpu_device_memory_manager.h"
#include "video_core/buffer_cache/guest_write_notice.h"
#include "video_core/texture_cache/image_view_base.h"
#include "video_core/texture_cache/compact_texture_table.h"
#include "video_core/texture_cache/depth_color_conversion.h"
#include "video_core/texture_cache/dirty_layers.h"
#include "video_core/texture_cache/discard_watch.h"
#include "video_core/texture_cache/lookup_memo.h"
#include "video_core/texture_cache/samples_helper.h"
#include "video_core/texture_cache/texture_cache_base.h"
#include "video_core/render_pages.h"
#include "video_core/quiet_pages.h"
#include "video_core/texture_cache/util.h"
#include "video_core/texture_cache/upload_staging.h"
#include "video_core/texture_cache/view_null_reason.h"
#include "video_core/frame_stats_session.h"
#include "video_core/textures/decoders.h"

namespace VideoCommon {

using Tegra::Texture::TICEntry;
using Tegra::Texture::TSCEntry;
using VideoCore::Surface::GetFormatType;
using VideoCore::Surface::PixelFormat;
using VideoCore::Surface::SurfaceType;
using namespace Common::Literals;

// The discard of contained images (7.10.18, step 2) and the step 1 counter pick their images with the same predicate
// (ClearCover::Discardable); this only reads the flags. 7.10-B7: IsDecoding is its own reason.
[[nodiscard]] inline ClearCover::Candidate DiscardCandidate(ImageFlagBits flags) {
    return {
        .sparse = True(flags & ImageFlagBits::Sparse),
        .remapped = True(flags & ImageFlagBits::Remapped),
        .asynchronous_decode = True(flags & ImageFlagBits::AsynchronousDecode),
        .decoding = True(flags & ImageFlagBits::IsDecoding),
    };
}

template <class P>
TextureCache<P>::TextureCache(Runtime& runtime_, Tegra::MaxwellDeviceMemoryManager& device_memory_)
    : runtime{runtime_}, device_memory{device_memory_} {
    // Configure null sampler
    TSCEntry sampler_descriptor{};
    sampler_descriptor.min_filter.Assign(Tegra::Texture::TextureFilter::Linear);
    sampler_descriptor.mag_filter.Assign(Tegra::Texture::TextureFilter::Linear);
    sampler_descriptor.mipmap_filter.Assign(Tegra::Texture::TextureMipmapFilter::Linear);
    sampler_descriptor.cubemap_anisotropy.Assign(1);

    // These values were chosen based on typical peak swizzle data sizes seen in some titles
    constexpr size_t SWIZZLE_DATA_BUFFER_INITIAL_CAPACITY = 8_MiB;
    constexpr size_t UNSWIZZLE_DATA_BUFFER_INITIAL_CAPACITY = 1_MiB;
    swizzle_data_buffer.resize_destructive(SWIZZLE_DATA_BUFFER_INITIAL_CAPACITY);
    unswizzle_data_buffer.resize_destructive(UNSWIZZLE_DATA_BUFFER_INITIAL_CAPACITY);

    // Make sure the first index is reserved for the null resources
    // This way the null resource becomes a compile time constant
    void(slot_images.insert(NullImageParams{}));
    void(slot_image_views.insert(runtime, NullImageViewParams{}));
    void(slot_samplers.insert(runtime, sampler_descriptor));

    if constexpr (HAS_DEVICE_MEMORY_INFO) {
        const s64 device_local_memory = static_cast<s64>(runtime.GetDeviceLocalMemory());
        const s64 min_spacing_expected = device_local_memory - 1_GiB;
        const s64 min_spacing_critical = device_local_memory - 512_MiB;
        const s64 mem_threshold = (std::min)(device_local_memory, TARGET_THRESHOLD);
        const s64 min_vacancy_expected = (6 * mem_threshold) / 10;
        const s64 min_vacancy_critical = (2 * mem_threshold) / 10;
        expected_memory = static_cast<u64>(
            (std::max)((std::min)(device_local_memory - min_vacancy_expected, min_spacing_expected),
                     DEFAULT_EXPECTED_MEMORY));
        critical_memory = static_cast<u64>(
            (std::max)((std::min)(device_local_memory - min_vacancy_critical, min_spacing_critical),
                     DEFAULT_CRITICAL_MEMORY));
        minimum_memory = static_cast<u64>((expected_memory * 3) / 4);
    } else {
        expected_memory = DEFAULT_EXPECTED_MEMORY + 512_MiB;
        critical_memory = DEFAULT_CRITICAL_MEMORY + 1_GiB;
        minimum_memory = 0;
    }

    const bool gpu_unswizzle_enabled = Settings::values.gpu_unswizzle_enabled.GetValue();

    if (gpu_unswizzle_enabled) {
        switch (Settings::values.gpu_unswizzle_texture_size.GetValue()) {
            case Settings::GpuUnswizzleSize::VerySmall:    gpu_unswizzle_maxsize = 16_MiB; break;
            case Settings::GpuUnswizzleSize::Small:        gpu_unswizzle_maxsize = 32_MiB; break;
            case Settings::GpuUnswizzleSize::Normal:       gpu_unswizzle_maxsize = 128_MiB; break;
            case Settings::GpuUnswizzleSize::Large:        gpu_unswizzle_maxsize = 256_MiB; break;
            case Settings::GpuUnswizzleSize::VeryLarge:    gpu_unswizzle_maxsize = 512_MiB; break;
            default:                                       gpu_unswizzle_maxsize = 128_MiB; break;
        }

        switch (Settings::values.gpu_unswizzle_stream_size.GetValue()) {
            case Settings::GpuUnswizzle::VeryLow: swizzle_chunk_size = 4_MiB; break;
            case Settings::GpuUnswizzle::Low:     swizzle_chunk_size = 8_MiB; break;
            case Settings::GpuUnswizzle::Normal:  swizzle_chunk_size = 16_MiB; break;
            case Settings::GpuUnswizzle::Medium:  swizzle_chunk_size = 32_MiB; break;
            case Settings::GpuUnswizzle::High:    swizzle_chunk_size = 64_MiB; break;
            default:                              swizzle_chunk_size = 16_MiB;
        }

        switch (Settings::values.gpu_unswizzle_chunk_size.GetValue()) {
            case Settings::GpuUnswizzleChunk::VeryLow: swizzle_slices_per_batch = 32; break;
            case Settings::GpuUnswizzleChunk::Low:     swizzle_slices_per_batch = 64; break;
            case Settings::GpuUnswizzleChunk::Normal:  swizzle_slices_per_batch = 128; break;
            case Settings::GpuUnswizzleChunk::Medium:  swizzle_slices_per_batch = 256; break;
            case Settings::GpuUnswizzleChunk::High:    swizzle_slices_per_batch = 512; break;
            default:                                   swizzle_slices_per_batch = 128;
        }
    } else {
        gpu_unswizzle_maxsize = 0;
        swizzle_chunk_size = 0;
        swizzle_slices_per_batch = 0;
    }
}

template <class P>
TextureCache<P>::~TextureCache() {
    while (!collect_downloads.empty()) {
        DropCollectDownload(collect_downloads.size() - 1);
    }
    if (rt_churn_relocated != 0 || rt_churn_retired != 0 || rt_churn_clear_exact != 0 ||
        rt_churn_depth_skip != 0 || collect_async_queued != 0) {
        LOG_INFO(HW_GPU,
                 "[TextureChurn] session relocated={} retired={} clear_exact={} depth_skip={} "
                 "async_gc(queued={} landed={} dropped={})",
                 rt_churn_relocated, rt_churn_retired, rt_churn_clear_exact, rt_churn_depth_skip,
                 collect_async_queued, collect_async_landed, collect_async_dropped);
    }
    DiscardWatch::Unpublish();
}

template <class P>
bool TextureCache<P>::QueueCollectDownload(ImageId image_id) {
    if constexpr (IMPLEMENTS_ASYNC_DOWNLOADS && requires { runtime.CurrentTick(); }) {
        constexpr size_t MaxQueued = 64;
        constexpr u64 MaxStaging = 256_MiB;
        Image& image = slot_images[image_id];
        if (True(image.flags & ImageFlagBits::Sparse)) {
            return false;
        }
        const u64 staging_bytes = image.unswizzled_size_bytes;
        if (collect_downloads.size() >= MaxQueued ||
            collect_download_staging + staging_bytes > MaxStaging) {
            return false;
        }
        auto map = runtime.DownloadStagingBuffer(staging_bytes, true);
        const auto copies = FullDownloadCopies(image.info);
        image.DownloadMemory(map, copies);
        const u64 memory_bytes = (image.HasScaled() ? GetScaledImageSizeBytes(image) : 0) +
                                 AccountedImageSize(image);
        collect_downloads.push_back(CollectDownload{
            .image_id = image_id,
            .map = map,
            .copies = copies,
            .tick = runtime.CurrentTick(),
            .frame = frame_tick,
            .lru_tick = lru_cache.Tick(image.lru_index),
            .image_modification = image.modification_tick,
            .cache_modification = modification_tick,
            .staging_bytes = staging_bytes,
            .memory_bytes = memory_bytes,
            .cpu_modified = True(image.flags & ImageFlagBits::CpuModified),
        });
        image.flags |= ImageFlagBits::CollectPending;
        collect_download_staging += staging_bytes;
        collect_download_memory += memory_bytes;
        total_used_memory -= (std::min)(total_used_memory, memory_bytes);
        ++collect_async_queued;
        return true;
    } else {
        (void)image_id;
        return false;
    }
}

template <class P>
void TextureCache<P>::DropCollectDownload(size_t index) {
    CollectDownload& entry = collect_downloads[index];
    slot_images[entry.image_id].flags &= ~ImageFlagBits::CollectPending;
    total_used_memory += entry.memory_bytes;
    collect_download_staging -= entry.staging_bytes;
    collect_download_memory -= entry.memory_bytes;
    if constexpr (IMPLEMENTS_ASYNC_DOWNLOADS) {
        runtime.FreeDeferredStagingBuffer(entry.map);
    }
    collect_downloads.erase(collect_downloads.begin() + static_cast<std::ptrdiff_t>(index));
}

template <class P>
void TextureCache<P>::DropCollectDownloadForImage(ImageId image_id) {
    for (size_t i = collect_downloads.size(); i-- > 0;) {
        if (collect_downloads[i].image_id == image_id) {
            DropCollectDownload(i);
            ++collect_async_dropped;
        }
    }
}

template <class P>
void TextureCache<P>::DropCollectDownloadsIn(DAddr cpu_addr, size_t size) {
    if (collect_downloads.empty() || size == 0) {
        return;
    }
    for (size_t i = collect_downloads.size(); i-- > 0;) {
        ImageBase& image = slot_images[collect_downloads[i].image_id];
        if (image.cpu_addr < cpu_addr + size && cpu_addr < image.cpu_addr + image.guest_size_bytes) {
            image.collect_cooldown_frame = frame_tick + 120;
            DropCollectDownload(i);
            ++collect_async_dropped;
        }
    }
}

template <class P>
void TextureCache<P>::LandCollectDownloads() {
    if constexpr (IMPLEMENTS_ASYNC_DOWNLOADS && requires { runtime.CurrentTick(); }) {
        if (collect_downloads.empty()) {
            return;
        }
        for (size_t i = 0; i < collect_downloads.size();) {
            CollectDownload& entry = collect_downloads[i];
            Image& image = slot_images[entry.image_id];
            if (False(image.flags & ImageFlagBits::Registered) ||
                lru_cache.Tick(image.lru_index) != entry.lru_tick) {
                if (True(image.flags & ImageFlagBits::Registered)) {
                    image.collect_cooldown_frame = frame_tick + 120;
                }
                DropCollectDownload(i);
                ++collect_async_dropped;
                continue;
            }
            bool written = !IsDownloadable(image) ||
                           image.modification_tick != entry.image_modification;
            if (!written && !entry.cpu_modified && True(image.flags & ImageFlagBits::CpuModified)) {
                written = true;
            }
            if (!written && runtime.IsFree(entry.tick)) {
                const ImageId self = entry.image_id;
                const u64 since = entry.cache_modification;
                ForEachImageInRegion(image.cpu_addr, image.guest_size_bytes,
                                     [&](ImageId other_id, ImageBase& other) {
                                         if (other_id != self && other.modification_tick > since) {
                                             written = true;
                                         }
                                     });
            }
            if (written) {
                image.collect_cooldown_frame = frame_tick + 120;
                DropCollectDownload(i);
                ++collect_async_dropped;
                continue;
            }
            if (!runtime.IsFree(entry.tick)) {
                ++i;
                continue;
            }
            const auto download_span = ReadDownload(runtime, entry.map, [] {});
            const auto swizzle = [&] {
                SwizzleImage(*gpu_memory, image.gpu_addr, image.info, entry.copies, download_span,
                             swizzle_data_buffer);
            };
            if (external_guest_write) {
                const auto uniform_write = begin_external_guest_write();
                NoteMappedGuestWriteChecked(*gpu_memory, image.gpu_addr, image.guest_size_bytes, swizzle,
                                            external_guest_write, external_guest_write_fallback);
            } else {
                swizzle();
            }
            const ImageId image_id = entry.image_id;
            DropCollectDownload(i);
            ++collect_async_landed;
            image.flags &= ~ImageFlagBits::GpuModified;
            if (True(image.flags & ImageFlagBits::Tracked)) {
                UntrackImage(image, image_id);
            }
            UnregisterImage(image_id);
            if (BackStats::Enabled()) {
                delete_path_stats = ResolveStats::DeleteCollectorHigh;
            }
            DeleteImage(image_id, image.scale_tick > frame_tick + 5);
        }
    }
}

template <class P>
void TextureCache<P>::RunGarbageCollector() {
    bool high_priority_mode = false;
    bool aggressive_mode = false;
    u64 ticks_to_destroy = 0;
    // Deletions per pass, spent only by an image the pass takes; what it skips counts against the cap of images looked
    // at (collector_budget.h, docs/gpu-contract-inventory.md 7.10.37), so the oldest images it may not take no longer
    // keep it from the ones behind them.
    CollectorBudget::Budget budget{};
    // collector_reach=skip-free (7.10.43): an image the pass may not take does not spend the cap of images looked at.
    const bool skip_free = Core::Policy::Session().collector_reach_skip_free;
    const auto Configure = [&](bool allow_aggressive) {
        high_priority_mode = total_used_memory >= expected_memory;
        aggressive_mode = allow_aggressive && total_used_memory >= critical_memory;
        ticks_to_destroy = aggressive_mode ? 10ULL : high_priority_mode ? 25ULL : 150ULL;
        budget = {.deletions = aggressive_mode ? 40U : (high_priority_mode ? 20U : 10U), .examined = 0, .walked = 0,
                  .refund_skips = skip_free};
    };
    // VM-1 (7.10.43), statistics only (medium level of the textures group): why the pass skips an image.
    const bool reach_stats = BackStats::Probes(BackStatsSelection::Group::Textures, BackStatsSelection::Level::Medium);
    // VM-1-D2 (7.10.46): what the diagnostic knows of the pass in hand, published as one unit when it ends, with the
    // clock of the whole pass (the LRU walk, the downloads and their waits for the GPU).
    CollectorBudget::PassRecord record{};
    const auto NoteSkipped = [reach_stats, &budget, &record](size_t reason) {
        budget.Skipped();
        if (reach_stats) {
            ++record.skipped[reason];
        }
    };
    const auto NotePass = [&budget, &record, reach_stats](u64 start) {
        if (reach_stats) {
            record.examined = budget.examined;
            record.walked = budget.walked;
            record.cut_examined = budget.cut_examined;
            record.cut_walked = budget.cut_walked;
            record.ticks = BackStats::Stamp() - start;
            BackStats::shared.collector_reach.Publish(
                record, CollectorBudget::SlowPassTicks(BackStats::TicksPerMicrosecond()));
        }
    };
    const auto Cleanup = [this, &budget, &record, reach_stats, &high_priority_mode, &aggressive_mode,
                          &NoteSkipped](ImageId image_id) {
        if (!budget.Examine()) {
            return true;
        }
        auto& image = slot_images[image_id];
        if (True(image.flags & ImageFlagBits::CollectPending)) {
            return false; // EXP121: already queued for async download & eviction
        }
        if (True(image.flags & ImageFlagBits::IsDecoding)) {
            NoteSkipped(2);
            return false;
        }
        const bool must_download = IsDownloadable(image) && False(image.flags & ImageFlagBits::BadOverlap);
        if (!aggressive_mode && True(image.flags & ImageFlagBits::CostlyLoad)) {
            NoteSkipped(0);
            return false;
        }
        if (!high_priority_mode && must_download) {
            NoteSkipped(1);
            return false;
        }
        static const bool async_gc = [] {
            const char* val = std::getenv("EDEN_TC_ASYNC_GC");
            const bool on = !(val != nullptr && val[0] == '0');
            LOG_INFO(HW_GPU, "[TextureGC] EDEN_TC_ASYNC_GC={}", on ? 1 : 0);
            return on;
        }();
        if (must_download && async_gc && frame_tick < image.collect_cooldown_frame) {
            NoteSkipped(1);
            return false;
        }
        budget.Deleted();
        if (must_download && async_gc && QueueCollectDownload(image_id)) {
            if (reach_stats) {
                ++record.downloads;
            }
            if (aggressive_mode && total_used_memory < critical_memory) {
                budget.deletions >>= 2;
                aggressive_mode = false;
            } else if (high_priority_mode && total_used_memory < expected_memory) {
                budget.deletions >>= 1;
                high_priority_mode = false;
            }
            return false;
        }
        if (must_download) {
            auto map = runtime.DownloadStagingBuffer(image.unswizzled_size_bytes);
            const auto copies = FullDownloadCopies(image.info);
            image.DownloadMemory(map, copies);
            const auto download_span = ReadDownload(runtime, map, [&] {
                // Statistics (docs/gpu-contract-inventory.md 7.10.19): the collector waits for the GPU once per
                // image it downloads; how often and for how long decides whether one wait per frame is worth it.
                const u64 wait_start = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full) ? BackStats::Stamp() : 0;
                runtime.Finish();
                if (wait_start != 0) {
                    BackStats::Add(BackStats::shared.collector_gpu_waits, 1);
                    BackStats::Add(BackStats::shared.collector_gpu_wait_ticks, BackStats::Stamp() - wait_start);
                }
            });
            const auto swizzle = [&] {
                SwizzleImage(*gpu_memory, image.gpu_addr, image.info, copies, download_span, swizzle_data_buffer);
            };
            if (external_guest_write) {
                const auto uniform_write = begin_external_guest_write();
                NoteMappedGuestWriteChecked(*gpu_memory, image.gpu_addr, image.guest_size_bytes, swizzle,
                                            external_guest_write, external_guest_write_fallback);
            } else {
                swizzle();
            }
            if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) {
                BackStats::Add(BackStats::shared.collector_downloads, 1);
            }
            if (reach_stats) {
                ++record.downloads;
            }
        }
        if (True(image.flags & ImageFlagBits::Tracked)) {
            UntrackImage(image, image_id);
        }
        UnregisterImage(image_id);
        if (BackStats::Enabled()) {
            delete_path_stats = aggressive_mode ? ResolveStats::DeleteCollectorAggressive
                                : high_priority_mode ? ResolveStats::DeleteCollectorHigh : ResolveStats::DeleteCollector;
        }
        DeleteImage(image_id, image.scale_tick > frame_tick + 5);
        if (aggressive_mode && total_used_memory < critical_memory) {
            budget.deletions >>= 2;
            aggressive_mode = false;
        } else if (high_priority_mode && total_used_memory < expected_memory) {
            budget.deletions >>= 1;
            high_priority_mode = false;
        }
        return false;
    };
    const auto RunPass = [&] {
        record = {};
        const u64 start = reach_stats ? BackStats::Stamp() : 0;
        lru_cache.ForEachItemBelow(frame_tick - ticks_to_destroy, Cleanup);
        NotePass(start);
    };
    Configure(false);
    RunPass();
    if (total_used_memory >= critical_memory) {
        Configure(true);
        RunPass();
    }
}

template <class P>
void TextureCache<P>::RunGarbageCollectorV2(u64 raw_used, bool idle_only) {
    bool high_priority_mode = false;
    bool aggressive_mode = false;
    u64 ticks_to_destroy = 0;
    u64 costly_min_age = (std::numeric_limits<u64>::max)();
    CollectorBudget::Budget budget{};
    const bool skip_free = Core::Policy::Session().collector_reach_skip_free;
    const auto Configure = [&](bool allow_aggressive, bool emergency) {
        if (idle_only) {
            high_priority_mode = false;
            aggressive_mode = false;
            ticks_to_destroy = 300ULL;
            costly_min_age = (std::numeric_limits<u64>::max)();
            budget = {.deletions = 8U, .examined = 0, .walked = 0, .refund_skips = skip_free};
            return;
        }
        high_priority_mode = total_used_memory >= expected_memory;
        aggressive_mode = allow_aggressive && total_used_memory >= critical_memory;
        if (aggressive_mode && emergency) {
            ticks_to_destroy = 15ULL;
            costly_min_age = 15ULL;
            budget = {.deletions = 40U, .examined = 0, .walked = 0, .refund_skips = skip_free};
        } else if (aggressive_mode) {
            ticks_to_destroy = 25ULL;
            costly_min_age = 60ULL;
            budget = {.deletions = 32U, .examined = 0, .walked = 0, .refund_skips = skip_free};
        } else if (high_priority_mode) {
            ticks_to_destroy = 60ULL;
            costly_min_age = 300ULL;
            budget = {.deletions = 20U, .examined = 0, .walked = 0, .refund_skips = skip_free};
        } else {
            ticks_to_destroy = 150ULL;
            costly_min_age = raw_used >= critical_memory ? 600ULL : 900ULL;
            budget = {.deletions = 10U, .examined = 0, .walked = 0, .refund_skips = skip_free};
        }
    };
    const bool reach_stats = BackStats::Probes(BackStatsSelection::Group::Textures, BackStatsSelection::Level::Medium);
    CollectorBudget::PassRecord record{};
    u32 pass_deleted = 0;
    const auto NoteSkipped = [reach_stats, &budget, &record](size_t reason) {
        budget.Skipped();
        if (reach_stats) {
            ++record.skipped[reason];
        }
    };
    const auto NotePass = [&budget, &record, reach_stats](u64 start) {
        if (reach_stats) {
            record.examined = budget.examined;
            record.walked = budget.walked;
            record.cut_examined = budget.cut_examined;
            record.cut_walked = budget.cut_walked;
            record.ticks = BackStats::Stamp() - start;
            BackStats::shared.collector_reach.Publish(
                record, CollectorBudget::SlowPassTicks(BackStats::TicksPerMicrosecond()));
        }
    };
    const auto Cleanup = [this, &budget, &record, reach_stats, &high_priority_mode, &aggressive_mode,
                          &costly_min_age, &pass_deleted, &NoteSkipped](ImageId image_id) {
        if (!budget.Examine()) {
            return true;
        }
        auto& image = slot_images[image_id];
        if (True(image.flags & ImageFlagBits::CollectPending)) {
            return false;
        }
        if (True(image.flags & ImageFlagBits::IsDecoding)) {
            NoteSkipped(2);
            return false;
        }
        const u64 image_tick = lru_cache.Tick(image.lru_index);
        const u64 image_age = frame_tick > image_tick ? frame_tick - image_tick : 0;
        const bool must_download = IsDownloadable(image) && False(image.flags & ImageFlagBits::BadOverlap);
        if (True(image.flags & ImageFlagBits::CostlyLoad) && image_age < costly_min_age) {
            NoteSkipped(0);
            return false;
        }
        if (!high_priority_mode && must_download) {
            NoteSkipped(1);
            return false;
        }
        static const bool async_gc = [] {
            const char* val = std::getenv("EDEN_TC_ASYNC_GC");
            const bool on = !(val != nullptr && val[0] == '0');
            LOG_INFO(HW_GPU, "[TextureGC] EDEN_TC_ASYNC_GC={}", on ? 1 : 0);
            return on;
        }();
        if (must_download && async_gc && frame_tick < image.collect_cooldown_frame) {
            NoteSkipped(1);
            return false;
        }
        budget.Deleted();
        ++pass_deleted;
        if (must_download && async_gc && QueueCollectDownload(image_id)) {
            if (reach_stats) {
                ++record.downloads;
            }
            if (aggressive_mode && total_used_memory < critical_memory) {
                budget.deletions >>= 2;
                aggressive_mode = false;
                costly_min_age = 300ULL;
            } else if (high_priority_mode && total_used_memory < expected_memory) {
                budget.deletions >>= 1;
                high_priority_mode = false;
                costly_min_age = 900ULL;
            }
            return false;
        }
        if (must_download) {
            auto map = runtime.DownloadStagingBuffer(image.unswizzled_size_bytes);
            const auto copies = FullDownloadCopies(image.info);
            image.DownloadMemory(map, copies);
            const auto download_span = ReadDownload(runtime, map, [&] {
                const u64 wait_start = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full) ? BackStats::Stamp() : 0;
                runtime.Finish();
                if (wait_start != 0) {
                    BackStats::Add(BackStats::shared.collector_gpu_waits, 1);
                    BackStats::Add(BackStats::shared.collector_gpu_wait_ticks, BackStats::Stamp() - wait_start);
                }
            });
            const auto swizzle = [&] {
                SwizzleImage(*gpu_memory, image.gpu_addr, image.info, copies, download_span, swizzle_data_buffer);
            };
            if (external_guest_write) {
                const auto uniform_write = begin_external_guest_write();
                NoteMappedGuestWriteChecked(*gpu_memory, image.gpu_addr, image.guest_size_bytes, swizzle,
                                            external_guest_write, external_guest_write_fallback);
            } else {
                swizzle();
            }
            if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) {
                BackStats::Add(BackStats::shared.collector_downloads, 1);
            }
            if (reach_stats) {
                ++record.downloads;
            }
        }
        if (True(image.flags & ImageFlagBits::Tracked)) {
            UntrackImage(image, image_id);
        }
        UnregisterImage(image_id);
        if (BackStats::Enabled()) {
            delete_path_stats = aggressive_mode ? ResolveStats::DeleteCollectorAggressive
                                : high_priority_mode ? ResolveStats::DeleteCollectorHigh : ResolveStats::DeleteCollector;
        }
        DeleteImage(image_id, image.scale_tick > frame_tick + 5);
        if (aggressive_mode && total_used_memory < critical_memory) {
            budget.deletions >>= 2;
            aggressive_mode = false;
            costly_min_age = 300ULL;
        } else if (high_priority_mode && total_used_memory < expected_memory) {
            budget.deletions >>= 1;
            high_priority_mode = false;
            costly_min_age = 900ULL;
        }
        return false;
    };
    const auto RunPass = [&] {
        pass_deleted = 0;
        if (frame_tick <= ticks_to_destroy) {
            return;
        }
        record = {};
        const u64 start = reach_stats ? BackStats::Stamp() : 0;
        lru_cache.ForEachItemBelow(frame_tick - ticks_to_destroy, Cleanup);
        NotePass(start);
    };
    Configure(false, false);
    RunPass();
    if (!idle_only && total_used_memory >= critical_memory) {
        Configure(true, false);
        RunPass();
        // Only touch <60-frame active textures if no >=60-frame textures remained to evict.
        if (total_used_memory >= critical_memory && pass_deleted == 0) {
            Configure(true, true);
            RunPass();
        }
    }
}

template <class P>
void TextureCache<P>::SweepSupersededTargets() {
    // docs/gpu-contract-inventory.md 7.10.37. Own port of the cold sweep of xDarkWindx/xFritchx 85c513f
    // (TextureCache::SweepColdImages and ColdSuperseded, switch EXP58): a render target the game replaced by one of
    // another shape over the same memory is deleted without a download once unused for MinIdleFrames, instead of
    // waiting for the collector, which takes a GPU-written image only above the expected memory and downloads it first.
    // Unlike the reference, the candidates are not a watch list that JoinImages fills with bad overlaps (a resized
    // target often becomes an alias instead) but a cursor over the image slots, kept from frame to frame: walking the
    // LRU from its cold end would meet the same old images that are never candidates (sampled textures) every frame and
    // stop there. And the newer image must cover the whole range, not merely overlap it. Under the cache lock that the
    // caller of TickFrame holds.
    namespace ST = SupersededTarget;
    // docs/back-thread-split-plan.md 3.38: the sweep's deletions feed the basic video memory line (`stats`); the gauge and
    // the kept reasons the full P8 line (`full_stats`), which also walks every GPU-only target for the gauge.
    const bool stats = BackStats::Enabled();
    const bool full_stats = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full);
    const size_t capacity = slot_images.capacity();
    const size_t visits = (std::min)(capacity, size_t{ST::MaxSlotsPerFrame});
    constexpr ImageFlagBits excluded = ImageFlagBits::Sparse | ImageFlagBits::Converted | ImageFlagBits::CostlyLoad |
                                       ImageFlagBits::Remapped | ImageFlagBits::AsynchronousDecode |
                                       ImageFlagBits::IsDecoding;
    const auto is_bound = [this](const ImageBase& image) {
        return std::ranges::any_of(image.image_view_ids, [this](ImageViewId view) {
            return render_targets.depth_buffer_id == view ||
                   std::ranges::find(render_targets.color_buffer_ids, view) != render_targets.color_buffer_ids.end();
        });
    };
    boost::container::small_vector<ST::Other, 16> others;
    boost::container::small_vector<ImageId, 16> other_ids;
    u32 walks = 0;
    u32 deleted = 0;
    bool recorded = false;
    for (size_t visit = 0; visit < visits; ++visit) {
        if (superseded_cursor >= capacity) {
            // A pass over every slot ended: the gauge is what this pass saw.
            superseded_cursor = 0;
            if (full_stats) {
                BackStats::shared.superseded_alive.store(superseded_alive_pass, std::memory_order_relaxed);
                BackStats::shared.superseded_alive_bytes.store(superseded_alive_pass_bytes, std::memory_order_relaxed);
            }
            superseded_alive_pass = 0;
            superseded_alive_pass_bytes = 0;
        }
        const ImageId image_id{superseded_cursor};
        if (!slot_images.contains(image_id) || False(slot_images[image_id].flags & ImageFlagBits::Registered)) {
            ++superseded_cursor;
            continue;
        }
        Image& image = slot_images[image_id];
        ST::Facts facts{
            .gpu_modified = True(image.flags & ImageFlagBits::GpuModified),
            .cpu_modified = True(image.flags & ImageFlagBits::CpuModified),
            .type_2d = image.info.type == ImageType::e2D,
            .levels = static_cast<u32>(image.info.resources.levels),
            .layers = static_cast<u32>(image.info.resources.layers),
            .samples = image.info.num_samples,
            .excluded_flags = True(image.flags & excluded) || image.info.is_sparse,
            // The two marks of a read: GetFlushArea (a CPU read through a flush area) and the DMA download path.
            .read_by_cpu = image.info.forced_flushed || image.info.dma_downloaded,
            .bound = false,
            .download_queued = false,
            .last_use = lru_cache.Tick(image.lru_index),
            .begin = image.cpu_addr,
            .end = image.cpu_addr_end,
            .width = image.info.size.width,
            .height = image.info.size.height,
            .format = static_cast<u32>(image.info.format),
        };
        ST::Reason reason = ST::JudgeOwn(facts, frame_tick);
        const bool gpu_target = reason != ST::Reason::NotGpuOnly && reason != ST::Reason::Shape;
        bool superseded = false;
        size_t coverer = 0;
        // The walk over the range is the bounded part: a candidate needs it, and with the statistics on so does every
        // GPU-only target, for the gauge.
        if (reason == ST::Reason::Delete || (full_stats && gpu_target)) {
            if (walks == ST::MaxCoverWalksPerFrame) {
                break; // This slot is the first one of the next frame.
            }
            ++walks;
            if (reason == ST::Reason::Delete) {
                facts.bound = is_bound(image);
                facts.download_queued = HasPendingImageDownload(image_id, uncommitted_downloads, committed_downloads);
            }
            others.clear();
            other_ids.clear();
            ForEachImageInRegion(image.cpu_addr, image.cpu_addr_end - image.cpu_addr, [&](ImageId other_id, Image& other) {
                // A sparse image's range is not its memory: it covers nothing here.
                if (other_id == image_id || True(other.flags & ImageFlagBits::Sparse)) {
                    return;
                }
                others.push_back({
                    .begin = other.cpu_addr,
                    .end = other.cpu_addr_end,
                    .width = other.info.size.width,
                    .height = other.info.size.height,
                    .format = static_cast<u32>(other.info.format),
                    .last_use = lru_cache.Tick(other.lru_index),
                });
                other_ids.push_back(other_id);
            });
            reason = ST::Decide(facts, others, frame_tick);
            coverer = ST::Coverer(facts, others);
            superseded = full_stats && ST::Superseded(facts, others, frame_tick);
        }
        ++superseded_cursor;
        const auto keep = [&](size_t counter) {
            if (full_stats) {
                BackStats::Add(BackStats::shared.superseded_kept[counter], 1);
            }
            if (superseded) {
                ++superseded_alive_pass;
                superseded_alive_pass_bytes += image.guest_size_bytes;
            }
        };
        if (reason != ST::Reason::Delete) {
            keep(static_cast<size_t>(reason));
            continue;
        }
        const Image& newer = slot_images[other_ids[coverer]];
        // Recorded before it is deleted, and not deleted if it cannot be recorded, as DiscardContainedImages does: a
        // discard nobody can alarm on is not allowed.
        // Sweep-B1: the newer image only covers the range; nothing says it wrote every texel (it may have been read, or
        // drawn in part), so its shape is recorded as an unproven write and every read of the old bytes alarms.
        if (!discarded_ranges.Add(image.cpu_addr, image.cpu_addr_end, DiscardShape(image.info, image.cpu_addr),
                                  DiscardedRanges::UnprovenWrite(DiscardShape(newer.info, newer.cpu_addr)))) {
            DiscardWatch::counters.refused_full.fetch_add(1, std::memory_order_relaxed);
            if (!superseded_refusal_logged) {
                superseded_refusal_logged = true;
                LOG_ERROR(HW_GPU,
                          "[SupersededTargets] the record of discarded ranges is full ({} ranges): superseded render "
                          "targets are kept from now on wherever they would need a new range, as with "
                          "superseded_targets=keep. First one kept: {:#x}..{:#x}",
                          DiscardedRanges::Set::MaxIntervals, image.cpu_addr, image.cpu_addr_end);
            }
            keep(0);
            continue;
        }
        recorded = true;
        if (stats) {
            BackStats::Add(BackStats::shared.superseded_deleted_bytes, image.guest_size_bytes);
            delete_path_stats = ResolveStats::DeleteSuperseded;
        }
        // As the collector deletes an image: views, framebuffers, aliases and overlaps are let go by DeleteImage, and
        // the image and its views wait in the delayed destruction rings for the GPU work that may still use them.
        if (True(image.flags & ImageFlagBits::Tracked)) {
            UntrackImage(image, image_id);
        }
        UnregisterImage(image_id);
        DeleteImage(image_id);
        if (++deleted == ST::MaxDeletionsPerFrame) {
            break;
        }
    }
    if (recorded) {
        // For the readers outside this cache: from here on a command read inside these ranges alarms.
        DiscardWatch::Publish(discarded_ranges);
    }
}

template <class P>
u64 TextureCache<P>::AccountedImageSize(const ImageBase& image) const noexcept {
    // The one size the collector's total (total_used_memory) adds on RegisterImage and takes off on DeleteImage, and
    // that the VM-0 census reads (7.10.38, VM-0-D1). Delegates to HostAccountedImageSize so level-trimmed huge 2D
    // arrays (host_level_offset != 0) are accounted at their actual host VRAM size instead of their multi-GB guest
    // footprint. The scaled copy is not in it: it comes and goes with ScaleUp and is accounted apart.
    return HostAccountedImageSize(image);
}

template <class P>
void TextureCache<P>::MaybeRunVideoMemoryCensus() {
    // VM-0 (docs/gpu-contract-inventory.md 7.10.38, 7.10.40), statistics only, under the cache lock that the caller of
    // TickFrame holds: one pass over the image slots per request of the report, in the first frame after it (a frame
    // costs one atomic load here). Its own cost is stored with the result: the pass stops mattering above 0.2 ms. The
    // sample is published whole (VideoMemoryCensus::SampleBox), so the report never reads cells of two passes. Called
    // after the superseded target sweep and before the collector's pass: the images it counts and the total it stores
    // are what the collector is about to decide on.
    const u64 request = BackStats::shared.video_memory_requested.load(std::memory_order_acquire);
    if (request == video_memory_census_taken) {
        return;
    }
    video_memory_census_taken = request;
    namespace VM = VideoMemoryCensus;
    const u64 start = BackStats::Stamp();
    VM::Census census;
    u64 scaled_bytes = 0;
    const size_t capacity = slot_images.capacity();
    for (size_t slot = 0; slot < capacity; ++slot) {
        const ImageId image_id{static_cast<u32>(slot)};
        if (!slot_images.contains(image_id) || False(slot_images[image_id].flags & ImageFlagBits::Registered)) {
            continue;
        }
        const Image& image = slot_images[image_id];
        census.Add(ClassOfImage(image), VM::AgeOf(frame_tick, lru_cache.Tick(image.lru_index)),
                   AccountedImageSize(image));
        // The scaled copy is not in the base the collector adds at registration: apart, so that the two are told.
        scaled_bytes += image.HasScaled() ? GetScaledImageSizeBytes(image) : 0;
    }
    VM::Sample sample;
    for (size_t cls = 0; cls < VM::ClassCount; ++cls) {
        for (size_t age = 0; age < VM::AgeCount; ++age) {
            sample.images[cls * VM::AgeCount + age] = census.images[cls][age];
            sample.bytes[cls * VM::AgeCount + age] = census.bytes[cls][age];
        }
    }
    sample.request = request;
    sample.stamp = start;
    sample.scaled_bytes = scaled_bytes;
    // What the collector decides on in this frame (after the sweep, before its pass) and where it came from.
    sample.collector_total = total_used_memory;
    sample.collector_from_driver = runtime.CanReportMemoryUsage();
    sample.passes = ++video_memory_census_passes;
    sample.pass_ticks = BackStats::Stamp() - start;
    BackStats::shared.video_memory_sample.Publish(sample);
}

template <class P>
VideoMemoryCensus::Class TextureCache<P>::ClassOfImage(const ImageBase& image) const noexcept {
    return VideoMemoryCensus::Classify(True(image.flags & ImageFlagBits::CostlyLoad), IsDownloadable(image),
                                       True(image.flags & ImageFlagBits::BadOverlap));
}

template <class P>
void TextureCache<P>::TickFrame() {
    // PD2-E5-T1: before anything ticks, so that the images and views a deferred framebuffer refers to are still alive.
    DrainPendingFramebufferRemovals();
    // EXP121: land completed async GC downloads before sizing/running this frame's collector pass.
    LandCollectDownloads();
    static const bool gc_v2 = [] {
        const char* const val = std::getenv("EDEN_GC_V2");
        const bool on = val != nullptr && val[0] == '1';
        if (on) {
            LOG_INFO(HW_GPU,
                     "[TextureGC] EDEN_GC_V2=1 (VMA 64 MiB blocks, dedicated >=8 MiB images, VMA free-slack "
                     "accounting, idle cold sweep, tiered CostlyLoad eviction, tight ImagePool, capped ASTC "
                     "transcode temp, lazy present raw_images, lean SMAA)");
        }
        return on;
    }();
    if constexpr (HAS_DEVICE_MEMORY_INFO && requires { runtime.GetDeviceMemoryBudget(); }) {
        // Switch 2 native-tiling titles stream far larger working sets (5-9 GiB) than the legacy
        // 4-6 GiB defaults: follow the Vulkan driver's live heap budget (re-checked every 30
        // frames, staying a safe margin below budget) so large GPUs do not thrash in critical GC
        // while smaller GPUs still collect before spilling (ported from zortos293/lichii).
        if (gpu_memory != nullptr && gpu_memory->UsesNativeTiling() &&
            (!native_thresholds_applied || budget_check_frames % 30 == 0)) {
            const u64 budget = runtime.GetDeviceMemoryBudget();
            if (budget > 2_GiB) {
                const u64 critical_margin = (std::min)(budget / 6, u64{2_GiB});
                const u64 expected_margin = (std::min)(budget / 8, u64{1_GiB});
                critical_memory = budget - (std::min)(critical_margin, budget / 2);
                expected_memory =
                    critical_memory - (std::min)(expected_margin, critical_memory / 2);
                minimum_memory = (expected_memory * 3) / 4;
                if (!native_thresholds_applied) {
                    native_thresholds_applied = true;
                    LOG_INFO(HW_GPU,
                             "Native tiling texture cache thresholds: expected={} MiB "
                             "critical={} MiB (driver budget={} MiB)",
                             expected_memory >> 20, critical_memory >> 20, budget >> 20);
                }
            }
        }
        if (native_thresholds_applied) {
            ++budget_check_frames;
        }
    }
    // If we can obtain the memory info, use it instead of the estimate. Without the images deleted in the last frames:
    // the driver counts them until the delayed destruction ring frees them, the estimate already took them out, and
    // counting them again kept the collector deleting for memory that was on its way out (7.10.37).
    u64 raw_used = total_used_memory;
    if (runtime.CanReportMemoryUsage()) {
        u64 used = sentenced_image_bytes.Exclude(runtime.GetDeviceMemoryUsage());
        used -= (std::min)(used, collect_download_memory);
        if constexpr (requires { runtime.PendingAsyncFreeBytes(); }) {
            used -= (std::min)(used, runtime.PendingAsyncFreeBytes());
        }
        raw_used = used;
        if (gc_v2 && raw_used > minimum_memory) {
            if constexpr (requires { runtime.GetAllocatorFreeSlackBytes(); }) {
                const u64 vma_slack = runtime.GetAllocatorFreeSlackBytes();
                used -= (std::min)(used, vma_slack);
            }
        }
        total_used_memory = used;
    }
    if (gc_v2 && (total_used_memory >= expected_memory || raw_used >= critical_memory)) {
        if constexpr (requires { runtime.FlushImagePool(); }) {
            const u64 pool_freed = runtime.FlushImagePool();
            total_used_memory -= (std::min)(total_used_memory, pool_freed);
            raw_used -= (std::min)(raw_used, pool_freed);
        }
    }
    if (BackStats::Enabled()) {
        // Statistics (P8, metric 7): the memory the collector decides on, as it sees it this frame.
        BackStats::shared.image_memory_used.store(total_used_memory, std::memory_order_relaxed);
        BackStats::shared.image_memory_expected.store(expected_memory, std::memory_order_relaxed);
        BackStats::shared.image_memory_critical.store(critical_memory, std::memory_order_relaxed);
    }
    // Before the collector: what the sweep deletes needs no download, and the collector then decides on less.
    if (Core::Policy::Session().superseded_targets_sweep) {
        SweepSupersededTargets();
    }
    if (BackStats::Probes(BackStatsSelection::Group::Textures, BackStatsSelection::Level::Medium)) {
        // VM-0 (7.10.42): after the sweep, before the collector's pass, so that the sample is what the collector decides on.
        MaybeRunVideoMemoryCensus();
    }
    if (gc_v2) {
        if (total_used_memory > minimum_memory || raw_used >= critical_memory) {
            RunGarbageCollectorV2(raw_used, false);
        } else if ((frame_tick & 7ULL) == 0 && frame_tick > 300ULL) {
            RunGarbageCollectorV2(raw_used, true);
        }
    } else if (total_used_memory > minimum_memory) {
        RunGarbageCollector();
    }
    sentenced_images.Tick();
    sentenced_image_bytes.Tick();
    sentenced_framebuffers.Tick();
    sentenced_image_view.Tick();
    TickAsyncDecode();
    TickAsyncUnswizzle();

    runtime.TickFrame();
    ++frame_tick;
    MarkBindlessHeapDirty();

    if constexpr (IMPLEMENTS_ASYNC_DOWNLOADS) {
        for (auto& buffer : async_buffers_death_ring) {
            runtime.FreeDeferredStagingBuffer(buffer);
        }
        async_buffers_death_ring.clear();
    }
}

template <class P>
const typename P::ImageView& TextureCache<P>::GetImageView(ImageViewId id) const noexcept {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcGetImageView);
    return slot_image_views[id];
}

template <class P>
typename P::ImageView& TextureCache<P>::GetImageView(ImageViewId id) noexcept {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcGetImageView);
    return slot_image_views[id];
}

template <class P>
typename P::ImageView& TextureCache<P>::GetImageView(u32 index) noexcept {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcGetImageView);
    // Not compute!
    const auto image_view_id = VisitImageView(index, false);
    return slot_image_views[image_view_id];
}

template <class P>
void TextureCache<P>::MarkModification(ImageId id) noexcept {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcMarkModification);
    MarkModification(slot_images[id], id);
}

template <class P>
void TextureCache<P>::FillImageViews(std::span<ImageViewInOut> views, bool compute, bool blacklist) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcFillImageViews);
    static thread_local LookupMemo<ImageViewId, 1024> memo;
    bool has_blacklisted = false;
    // Statistics (perf-ledger.md 4, P8): the work of this call by path. Graphics only, which is the `resolve` span of a
    // draw and runs on the thread that prepares draws.
    // Not on the helper thread of draw_sides=parallel: what End adds to is the back thread's (docs/draw-path-plan.md 26).
    const bool measure = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full) && !compute;
    if (measure) {
        ResolveStats::Begin(views.size());
    }
    do {
        has_deleted_images = false;
        if (blacklist) {
            has_blacklisted = false;
        }
        // A pass that deletes images is repeated, so the memo only lives for one pass.
        memo.Reset();
        for (ImageViewInOut& view : views) {
            if (const ImageViewId* const known = memo.Find(view.index)) {
                view.id = *known;
            } else {
                view.id = VisitImageView(view.index, compute);
                memo.Store(view.index, view.id);
            }
            if (blacklist) {
                if (view.blacklist && view.id != NULL_IMAGE_VIEW_ID) {
                    const ImageViewBase& image_view = slot_image_views[view.id];
                    auto& image = slot_images[image_view.image_id];
                    has_blacklisted |= ScaleDown(image);
                    image.scale_rating = 0;
                }
            }
        }
    } while (has_deleted_images || (blacklist && has_blacklisted));
    if (measure) {
        ResolveStats::End();
    }
}

template <class P>
void TextureCache<P>::CheckFeedbackLoop(std::span<const ImageViewInOut> views) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcCheckFeedbackLoop);
    CheckFeedbackLoop(views, {});
}

template <class P>
void TextureCache<P>::CheckFeedbackLoop(std::span<const ImageViewInOut> views,
                                        std::span<const ImageViewId> more_ids,
                                        std::span<const FeedbackBank> banks) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcCheckFeedbackLoop);
    if (!Settings::values.barrier_feedback_loops.GetValue()) {
        return;
    }

    if (render_targets_serial == last_feedback_loop_serial &&
        texture_bindings_serial == last_feedback_texture_serial) {
        if (last_feedback_loop_result) {
            runtime.BarrierFeedbackLoop();
        }
        return;
    }

    if (rt_active_mask == 0) {
        last_feedback_loop_serial = render_targets_serial;
        last_feedback_texture_serial = texture_bindings_serial;
        last_feedback_loop_result = false;
        return;
    }
    const u32 depth_bit = 1u << NUM_RT;
    const bool depth_active = (rt_active_mask & depth_bit) != 0;

    // True if sampling this view needs the barrier.
    const auto needs_barrier = [&](ImageViewId view_id) {
        if (!view_id) {
            return false;
        }
        for (size_t i = 0; i < 8; ++i) {
            if ((rt_active_mask & (1u << i)) && view_id == render_targets.color_buffer_ids[i]) {
                return false;
            }
        }
        if (depth_active && view_id == render_targets.depth_buffer_id) {
            return false;
        }
        const ImageId view_image_id = slot_image_views[view_id].image_id;
        for (size_t i = 0; i < 8; ++i) {
            if ((rt_active_mask & (1u << i)) && view_image_id == rt_image_id[i]) {
                return false;
            }
        }
        return depth_active && view_image_id == rt_depth_image_id;
    };
    const bool depth_can_feed_back = [&] {
        if (!depth_active) {
            return false;
        }
        for (size_t i = 0; i < 8; ++i) {
            if ((rt_active_mask & (1u << i)) && rt_depth_image_id == rt_image_id[i]) {
                return false;
            }
        }
        return true;
    }();
    const auto bank_needs_barrier = [&](const FeedbackBank& bank) {
        if (bank.stamp == 0) {
            for (const ImageViewId view_id : bank.ids) {
                if (needs_barrier(view_id)) {
                    return true;
                }
            }
            return false;
        }
        auto [it, is_new] = feedback_bank_images.try_emplace(bank.stamp);
        auto& pairs = it->second;
        if (is_new) {
            pairs.reserve(bank.ids.size());
            for (const ImageViewId view_id : bank.ids) {
                if (view_id) {
                    pairs.emplace_back(slot_image_views[view_id].image_id, view_id);
                }
            }
            std::ranges::sort(pairs, [](const auto& lhs, const auto& rhs) {
                return lhs.first.index < rhs.first.index;
            });
        }
        auto first = std::ranges::lower_bound(pairs, rt_depth_image_id.index, {},
                                              [](const auto& pair) { return pair.first.index; });
        for (; first != pairs.end() && first->first == rt_depth_image_id; ++first) {
            if (needs_barrier(first->second)) {
                return true;
            }
        }
        return false;
    };
    const bool requires_barrier = [&] {
        if (!depth_can_feed_back) {
            return false;
        }
        for (const auto& view : views) {
            if (needs_barrier(view.id)) {
                return true;
            }
        }
        if (!banks.empty()) {
            if (feedback_bank_generation != view_generation || feedback_bank_images.size() > 4096) {
                feedback_bank_images.clear();
                feedback_bank_generation = view_generation;
            }
            for (const FeedbackBank& bank : banks) {
                if (bank_needs_barrier(bank)) {
                    return true;
                }
            }
            return false;
        }
        for (const ImageViewId view_id : more_ids) {
            if (needs_barrier(view_id)) {
                return true;
            }
        }
        return false;
    }();

    last_feedback_loop_serial = render_targets_serial;
    last_feedback_texture_serial = texture_bindings_serial;
    last_feedback_loop_result = requires_barrier;
    if (requires_barrier) {
        runtime.BarrierFeedbackLoop();
    }
}

template <class P>
bool TextureCache<P>::SamplesRenderTarget(std::span<const ImageViewInOut> views,
                                          std::span<const ImageViewId> more_ids,
                                          std::span<const FeedbackBank> banks) {
    return SamplesTarget(views, more_ids, banks, true);
}

template <class P>
bool TextureCache<P>::SamplesColorTarget(std::span<const ImageViewInOut> views,
                                         std::span<const ImageViewId> more_ids,
                                         std::span<const FeedbackBank> banks) {
    return SamplesTarget(views, more_ids, banks, false);
}

template <class P>
bool TextureCache<P>::SamplesTarget(std::span<const ImageViewInOut> views, std::span<const ImageViewId> more_ids,
                                    std::span<const FeedbackBank> banks, bool with_depth) {
    const bool depth_active = with_depth && (rt_active_mask & (1u << NUM_RT)) != 0;
    const u32 color_mask = rt_active_mask & ((1u << NUM_RT) - 1u);
    if (!depth_active && color_mask == 0) {
        return false;
    }
    const auto matches_image = [&](ImageId img) noexcept -> bool {
        if (depth_active && img == rt_depth_image_id) {
            return true;
        }
        for (u32 m = color_mask; m != 0; m &= m - 1) {
            if (img == rt_image_id[std::countr_zero(m)]) {
                return true;
            }
        }
        return false;
    };
    const auto matches_view = [&](ImageViewId view_id) noexcept -> bool {
        if (!view_id) {
            return false;
        }
        return matches_image(slot_image_views[view_id].image_id);
    };
    for (const auto& view : views) {
        if (matches_view(view.id)) {
            return true;
        }
    }
    if (!banks.empty()) {
        if (feedback_bank_generation != view_generation || feedback_bank_images.size() > 4096) {
            feedback_bank_images.clear();
            feedback_bank_generation = view_generation;
        }
        const auto bank_has_image = [&](const auto& pairs, ImageId target) noexcept -> bool {
            const auto it = std::ranges::lower_bound(pairs, target.index, {},
                                                     [](const auto& pair) { return pair.first.index; });
            return it != pairs.end() && it->first == target;
        };
        for (const FeedbackBank& bank : banks) {
            if (bank.stamp == 0) {
                for (const ImageViewId view_id : bank.ids) {
                    if (matches_view(view_id)) {
                        return true;
                    }
                }
                continue;
            }
            auto [it, is_new] = feedback_bank_images.try_emplace(bank.stamp);
            auto& pairs = it->second;
            if (is_new) {
                pairs.reserve(bank.ids.size());
                for (const ImageViewId view_id : bank.ids) {
                    if (view_id) {
                        pairs.emplace_back(slot_image_views[view_id].image_id, view_id);
                    }
                }
                std::ranges::sort(pairs, [](const auto& lhs, const auto& rhs) {
                    return lhs.first.index < rhs.first.index;
                });
            }
            if (depth_active && bank_has_image(pairs, rt_depth_image_id)) {
                return true;
            }
            for (u32 m = color_mask; m != 0; m &= m - 1) {
                if (bank_has_image(pairs, rt_image_id[std::countr_zero(m)])) {
                    return true;
                }
            }
        }
        return false;
    }
    for (const ImageViewId view_id : more_ids) {
        if (matches_view(view_id)) {
            return true;
        }
    }
    return false;
}

template <class P>
typename P::Sampler* TextureCache<P>::GetSampler(u32 index, bool compute) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcGetSampler);
    return &slot_samplers[GetSamplerId(index, compute)];
}

template <class P>
SamplerId TextureCache<P>::GetSamplerId(u32 index, bool compute) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcGetSamplerId);
    auto& table = compute ? channel_state->compute_sampler_table : channel_state->graphics_sampler_table;
    if (index > table.current_limit) {
        VideoCommon::NoteHealth(VideoCommon::HealthSign::SamplerIndexPastPool);
        static Common::LogBudget budget; // was a trace line (native-shader-gaps.md S15.75)
        if (const auto note = budget.Next(); note.log) {
            LOG_WARNING(HW_GPU, "sampler index {:#x} is past the pool (limit {:#x}, {}, total {}): the null sampler is bound",
                        index, table.current_limit, compute ? "compute" : "graphics", note.total);
        }
        return NULL_SAMPLER_ID;
    }
    auto& sampler_ids = compute ? channel_state->compute_sampler_ids : channel_state->graphics_sampler_ids;
    TSCEntry descriptor;
    if (table.ReadIfChanged(*gpu_memory, index, descriptor)) {
        auto const id = FindSampler(descriptor, compute);
        if (index >= sampler_ids.size()) {
            sampler_ids.resize(size_t{index} + 1);
        }
        sampler_ids[index] = id;
        return id;
    }
    return sampler_ids[index];
}

template <class P>
const typename P::Sampler& TextureCache<P>::GetSampler(SamplerId id) const noexcept {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcGetSampler);
    return slot_samplers[id];
}

template <class P>
typename P::Sampler& TextureCache<P>::GetSampler(SamplerId id) noexcept {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcGetSampler);
    return slot_samplers[id];
}

template <class P>
void TextureCache<P>::SynchronizeComputeDescriptors(const RenderView::ComputeTables& tables) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcSynchronizeDescriptors);
    bool bindings_changed = false;
    if (channel_state->compute_sampler_table.Synchronize(tables.tsc_address, tables.tsc_limit))
        bindings_changed = true;
    if (channel_state->compute_image_table.Synchronize(tables.tic_address, tables.tic_limit))
        bindings_changed = true;
    if (bindings_changed) {
        ++texture_bindings_serial;
        MarkBindlessHeapDirty();
    }
}

template <class P>
void TextureCache<P>::SynchronizeGraphicsDescriptors() {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcSynchronizeDescriptors);
    const bool linked_tsc = maxwell3d->regs.sampler_binding == Tegra::Engines::Maxwell3D::Regs::SamplerBinding::ViaHeaderBinding;
    const u32 tic_limit = maxwell3d->regs.tex_header.limit;
    const u32 tsc_limit = linked_tsc ? tic_limit : maxwell3d->regs.tex_sampler.limit;
    bool bindings_changed = false;
    if (channel_state->graphics_sampler_table.Synchronize(maxwell3d->regs.tex_sampler.Address(), tsc_limit))
        bindings_changed = true;
    if (channel_state->graphics_image_table.Synchronize(maxwell3d->regs.tex_header.Address(), tic_limit))
        bindings_changed = true;
    if (bindings_changed) {
        ++texture_bindings_serial;
        MarkBindlessHeapDirty();
    }
}

template <class P>
bool TextureCache<P>::RescaleRenderTargets() {
    auto& flags = maxwell3d->dirty.flags;
    u32 scale_rating = 0;
    bool rescaled = false;
    std::array<ImageId, NUM_RT> tmp_color_images{};
    ImageId tmp_depth_image{};
    do {
        DrawSplit::WriteFlag(flags, Dirty::RenderTargets, false, DrawSides::Site::DirtyRenderTargets);

        has_deleted_images = false;
        // Render target control is used on all render targets, so force look ups when this one is
        // up
        const bool force = DrawSplit::ReadFlag(flags, Dirty::RenderTargetControl);
        DrawSplit::WriteFlag(flags, Dirty::RenderTargetControl, false, DrawSides::Site::DirtyRenderTargets);

        scale_rating = 0;
        bool any_rescaled = false;
        bool can_rescale = true;
        const auto check_rescale = [&](ImageViewId view_id, ImageId& id_save) {
            if (view_id != NULL_IMAGE_VIEW_ID && view_id != ImageViewId{}) {
                const auto& view = slot_image_views[view_id];
                const auto image_id = view.image_id;
                id_save = image_id;
                auto& image = slot_images[image_id];
                can_rescale &= ImageCanRescale(image);
                any_rescaled |= True(image.flags & ImageFlagBits::Rescaled) ||
                                GetFormatType(image.info.format) != SurfaceType::ColorTexture;
                scale_rating = std::max<u32>(scale_rating, image.scale_tick <= frame_tick
                                                               ? image.scale_rating + 1U
                                                               : image.scale_rating);
            } else {
                id_save = CORRUPT_ID;
            }
        };
        for (size_t index = 0; index < NUM_RT; ++index) {
            ImageViewId& color_buffer_id = render_targets.color_buffer_ids[index];
            if (DrawSplit::ReadFlag(flags, Dirty::ColorBuffer0 + index) || force) {
                DrawSplit::WriteFlag(flags, Dirty::ColorBuffer0 + index, false, DrawSides::Site::DirtyRenderTargets);
                BindRenderTarget(&color_buffer_id, FindColorBuffer(index));
            }
            check_rescale(color_buffer_id, tmp_color_images[index]);
        }
        if (DrawSplit::ReadFlag(flags, Dirty::ZetaBuffer) || force) {
            DrawSplit::WriteFlag(flags, Dirty::ZetaBuffer, false, DrawSides::Site::DirtyRenderTargets);
            BindRenderTarget(&render_targets.depth_buffer_id, FindDepthBuffer());
        }
        check_rescale(render_targets.depth_buffer_id, tmp_depth_image);

        if (can_rescale) {
            rescaled = any_rescaled || scale_rating >= 2;
            const auto scale_up = [this](ImageId image_id) {
                if (image_id != CORRUPT_ID) {
                    Image& image = slot_images[image_id];
                    ScaleUp(image);
                }
            };
            if (rescaled) {
                for (size_t index = 0; index < NUM_RT; ++index) {
                    scale_up(tmp_color_images[index]);
                }
                scale_up(tmp_depth_image);
                scale_rating = 2;
            }
        } else {
            rescaled = false;
            const auto scale_down = [this](ImageId image_id) {
                if (image_id != CORRUPT_ID) {
                    Image& image = slot_images[image_id];
                    ScaleDown(image);
                }
            };
            for (size_t index = 0; index < NUM_RT; ++index) {
                scale_down(tmp_color_images[index]);
            }
            scale_down(tmp_depth_image);
            scale_rating = 1;
        }
    } while (has_deleted_images);
    const auto set_rating = [this, scale_rating](ImageId image_id) {
        if (image_id != CORRUPT_ID) {
            Image& image = slot_images[image_id];
            image.scale_rating = scale_rating;
            if (image.scale_tick <= frame_tick) {
                image.scale_tick = frame_tick + 1;
            }
        }
    };
    for (size_t index = 0; index < NUM_RT; ++index) {
        set_rating(tmp_color_images[index]);
    }
    set_rating(tmp_depth_image);

    return rescaled;
}

template <class P>
void TextureCache<P>::UpdateRenderTargets(bool is_clear, const ClearCover::Clear* clear_cover) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcUpdateRenderTargets);
    using namespace VideoCommon::Dirty;
    auto& flags = maxwell3d->dirty.flags;
    if (!DrawSplit::ReadFlag(flags, Dirty::RenderTargets)) {
        for (size_t index = 0; index < NUM_RT; ++index) {
            ImageViewId& color_buffer_id = render_targets.color_buffer_ids[index];
            PrepareImageView(color_buffer_id, true, is_clear && IsFullClear(color_buffer_id));
        }
        const ImageViewId depth_buffer_id = render_targets.depth_buffer_id;
        PrepareImageView(depth_buffer_id, true, is_clear && IsFullClear(depth_buffer_id));
        return;
    }

    const VideoCommon::RenderTargets previous_render_targets = render_targets;
    // The targets are found or created inside RescaleRenderTargets: only there the clear is known to the creation.
    render_target_clear = is_clear ? clear_cover : nullptr;
    const bool rescaled = RescaleRenderTargets();
    render_target_clear = nullptr;
    if (is_rescaling != rescaled) {
        DrawSplit::WriteFlag(flags, Dirty::RescaleViewports, true, DrawSides::Site::DirtyRescale);
        DrawSplit::WriteFlag(flags, Dirty::RescaleScissors, true, DrawSides::Site::DirtyRescale);
        is_rescaling = rescaled;
    }

    for (size_t index = 0; index < NUM_RT; ++index) {
        ImageViewId& color_buffer_id = render_targets.color_buffer_ids[index];
        PrepareImageView(color_buffer_id, true, is_clear && IsFullClear(color_buffer_id));
    }
    const ImageViewId depth_buffer_id = render_targets.depth_buffer_id;

    PrepareImageView(depth_buffer_id, true, is_clear && IsFullClear(depth_buffer_id));

    rt_active_mask = 0;
    rt_image_id = {};
    for (size_t i = 0; i < rt_image_id.size(); ++i) {
        if (ImageViewId const view = render_targets.color_buffer_ids[i]; view) {
            rt_active_mask |= 1u << i;
            rt_image_id[i] = slot_image_views[view].image_id;
        }
    }
    if (depth_buffer_id) {
        rt_active_mask |= (1u << NUM_RT);
        rt_depth_image_id = slot_image_views[depth_buffer_id].image_id;
    } else {
        rt_depth_image_id = ImageId{};
    }

    for (size_t index = 0; index < NUM_RT; ++index) {
        render_targets.draw_buffers[index] = static_cast<u8>(maxwell3d->regs.rt_control.Map(index));
    }
    u32 up_scale = 1;
    u32 down_shift = 0;
    if (is_rescaling) {
        up_scale = Settings::values.resolution_info.up_scale;
        down_shift = Settings::values.resolution_info.down_shift;
    }
    render_targets.size = Extent2D{
        (maxwell3d->regs.surface_clip.width * up_scale) >> down_shift,
        (maxwell3d->regs.surface_clip.height * up_scale) >> down_shift,
    };
    render_targets.is_rescaled = is_rescaling;

    if (render_targets != previous_render_targets) {
        ++render_targets_serial;
    }

    DrawSplit::WriteFlag(flags, Dirty::DepthBiasGlobal, true, DrawSides::Site::DirtyDepthBias);
}

template <class P>
typename P::Framebuffer* TextureCache<P>::GetFramebuffer() {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcGetFramebuffer);
    if (last_framebuffer_id && last_framebuffer_serial == render_targets_serial) {
        return &slot_framebuffers[last_framebuffer_id];
    }
    const FramebufferId framebuffer_id = GetFramebufferId(render_targets);
    last_framebuffer_id = framebuffer_id;
    last_framebuffer_serial = render_targets_serial;
    return &slot_framebuffers[framebuffer_id];
}

template <class P>
ImageViewId TextureCache<P>::VisitImageView(u32 index, bool compute) {
    auto& table = compute ? channel_state->compute_image_table : channel_state->graphics_image_table;
    if (index > table.current_limit) {
        // Was a trace line: the shader then samples the null view and nothing said so (native-shader-gaps.md S15.75).
        // The warning also says whether the index would be a header byte offset (index * 32) inside the pool, the
        // form Frizti/Fritchii fritchii-v5.8.4 (4f5c531, textures/texture.h TextureHeaderIndex) reads on Switch 2.
        VideoCommon::NoteHealth(VideoCommon::HealthSign::ViewIndexPastPool);
        static Common::LogBudget budget;
        if (const auto note = budget.Next(); note.log) {
            LOG_WARNING(HW_GPU,
                        "image view index {:#x} is past the pool (limit {:#x}, {}, total {}): the null view is bound; "
                        "as a header byte offset it would be index {:#x}, {} the pool; native tiling {}",
                        index, table.current_limit, compute ? "compute" : "graphics", note.total, index / 32,
                        index % 32 == 0 && index / 32 <= table.current_limit ? "inside" : "not inside",
                        gpu_memory->UsesNativeTiling());
        }
        return NULL_IMAGE_VIEW_ID;
    }
    auto& view_ids = compute ? channel_state->compute_image_view_ids : channel_state->graphics_image_view_ids;
    // Statistics: whether the entry was read before, to tell a rewritten entry from a first read (Read says "new" for both).
    const bool stats = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full); // the full P8 line (3.38)
    const bool read_before = stats && table.IsRead(index);
    // Is new (on the tegra engine side)?
    TICEntry descriptor;
    if (table.ReadIfChanged(*gpu_memory, index, descriptor)) {
        if (stats) {
            BackStats::Add(read_before ? BackStats::shared.image_entry_rewritten : BackStats::shared.image_entry_first, 1);
            ++ResolveStats::call.new_entries;
        }
        const ResolveStats::Scope scope{ResolveStats::NewEntry};
        if (index >= view_ids.size()) {
            view_ids.resize(size_t{index} + 1);
        }
        if (IsValidEntry(*gpu_memory, descriptor)) {
            // Is new (registered view) on the texture cache side?
            const auto [pair, is_new_tc] = channel_state->image_views.try_emplace(descriptor);
            if (is_new_tc) {
                pair->second = CreateImageView(descriptor);
                // The null view belongs to no image and is never removed: no record (V2.1).
                if (pair->second != NULL_IMAGE_VIEW_ID) {
                    image_view_descriptors.Record(pair->second, current_channel_id, descriptor);
                }
            }
            PrepareImageView(pair->second, false, false);
            view_ids[index] = pair->second;
            return pair->second;
        }
        // R5 (S16.16 M-6): why the entry got the null view, classified only now that IsValidEntry said no.
        const GPUVAddr entry_address = descriptor.Address();
        const VideoCommon::HealthSign reason = VideoCommon::InvalidTextureEntryReason(entry_address);
        const u64 total = VideoCommon::NoteHealth(reason);
        if (reason == VideoCommon::HealthSign::ViewNullUnmapped) {
            static Common::LogBudget budget;
            if (budget.Next().log) {
                LOG_WARNING(HW_GPU, "texture entry not mapped: the null view is bound (gpu_addr={:#x}, total {})",
                            entry_address, total);
            }
        }
        view_ids[index] = NULL_IMAGE_VIEW_ID;
        return NULL_IMAGE_VIEW_ID;
    }
    const ImageViewId view_id = view_ids[index];
    if (view_id != NULL_IMAGE_VIEW_ID)
        PrepareImageView(view_id, false, false);
    return view_id;
}

template <class P>
FramebufferId TextureCache<P>::GetFramebufferId(const RenderTargets& key) {
    DrainPendingFramebufferRemovals(); // PD2-E5-T1: the slot insert below must not find a deferred one beside it
    if (const FramebufferId framebuffer_id = framebuffers.Find(key); framebuffer_id) {
        return framebuffer_id;
    }
    std::array<ImageView*, NUM_RT> color_buffers;
    std::ranges::transform(key.color_buffer_ids, color_buffers.begin(), [this](ImageViewId id) {
        return id ? &slot_image_views[id] : nullptr;
    });
    ImageView* const depth_buffer = key.depth_buffer_id ? &slot_image_views[key.depth_buffer_id] : nullptr;
    runtime.FlushDeferredClear();
    const FramebufferId framebuffer_id = slot_framebuffers.insert(runtime, color_buffers, depth_buffer, key);
    std::array<ImageViewId, NUM_RT + 1> views;
    std::ranges::copy(key.color_buffer_ids, views.begin());
    views.back() = key.depth_buffer_id;
    framebuffers.Insert(key, framebuffer_id, views);
    return framebuffer_id;
}

template <class P>
void TextureCache<P>::WriteMemory(DAddr cpu_addr, size_t size) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcWriteMemory);
    ForEachImageInRegion(cpu_addr, size, [this, cpu_addr, size](ImageId image_id, Image& image) {
        if (UploadsByLayer(image)) {
            MarkLayersWritten(image_id, image, cpu_addr, size);
            return;
        }
        if (True(image.flags & ImageFlagBits::CpuModified)) {
            return;
        }
        image.flags |= ImageFlagBits::CpuModified;
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) {
            // Statistics (P8): how much of the image the write that marks it covers. A write of a few bytes that marks
            // a large image is what marking by page looks like.
            const u64 begin = (std::max<u64>)(cpu_addr, image.cpu_addr);
            const u64 end = (std::min<u64>)(u64{cpu_addr} + size, image.cpu_addr_end);
            const u64 covered = end > begin ? end - begin : 0;
            BackStats::Add(BackStats::shared.image_marks, 1);
            if (covered * 100 < image.guest_size_bytes) {
                BackStats::Add(BackStats::shared.image_small_marks, 1);
                BackStats::Add(BackStats::shared.image_small_mark_bytes, image.guest_size_bytes);
            }
        }
        ++bank_generation; // The next preparation uploads it (reused banks skip preparation)
        if (True(image.flags & ImageFlagBits::Tracked)) {
            UntrackImage(image, image_id);
        }
    });
}

template <class P>
bool TextureCache<P>::WriteMemoryWouldMark(DAddr cpu_addr, size_t size) {
    bool would_mark = false;
    ForEachImageInRegion(cpu_addr, size, [this, &would_mark](ImageId, Image& image) {
        would_mark = !True(image.flags & ImageFlagBits::CpuModified) ||
                     (UploadsByLayer(image) && !image.dirty_layers.empty());
        return would_mark;
    });
    return would_mark;
}

template <class P>
void TextureCache<P>::ArmQuietPages(ImageId image_id, const ImageBase& image) {
    // docs/critical-path-study.md 10.126: the general map and the texture owner's, together.
    QuietPages* const quiet = SessionQuietPages();
    QuietPages* const owner = SessionOwnerQuietPages(QuietOwner::Texture);
    if (quiet == nullptr && owner == nullptr) {
        return;
    }
    if (False(image.flags & ImageFlagBits::Sparse)) {
        ArmOwnerPages(quiet, owner, image.cpu_addr, image.guest_size_bytes);
        return;
    }
    // The pages of a sparse image are its segments (RegisterImage), not one range from cpu_addr.
    const auto it = sparse_views.find(image_id);
    if (it == sparse_views.end()) {
        ArmOwnerPages(quiet, owner, image.cpu_addr, image.guest_size_bytes);
        return;
    }
    for (const ImageMapId map_id : it->second) {
        const ImageMapView& map = slot_map_views[map_id];
        ArmOwnerPages(quiet, owner, map.cpu_addr, map.size);
    }
}

template <class P>
bool TextureCache<P>::IsDownloadable(const ImageBase& image) const noexcept {
    if (!image.IsSafeGpuCopy() || image.host_level_offset != 0) {
        return false;
    }
    if (image.info.num_samples == 1) {
        return true;
    }
    if constexpr (P::HAS_MSAA_DOWNLOADS) {
        return runtime.CanDownloadMsaa(image.info);
    } else {
        return false;
    }
}

template <class P>
void TextureCache<P>::DownloadMemory(DAddr cpu_addr, size_t size, bool from_cpu_read) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcDownloadMemory);
    if (confirmed_gpu_images_active) [[unlikely]] {
        confirmed_gpu_images.EvictRange(cpu_addr, size);
    }
    if (!discarded_ranges.Empty()) {
        // Before anything else, and whether or not an image is downloaded below: the reader is about to use these
        // bytes of the guest memory, and an image discarded here would have been written back to them.
        ObserveDiscardedRead(cpu_addr, size);
    }
    boost::container::small_vector<ImageId, 16> images;
    bool saw_clean_image = false;
    ForEachImageInRegion(cpu_addr, size, [this, &images, &saw_clean_image](ImageId image_id, ImageBase& image) {
        if (!IsDownloadable(image)) {
            if (False(image.flags & ImageFlagBits::GpuModified) && image.info.forced_flushed) {
                saw_clean_image = true;
            }
            return;
        }
        images.push_back(image_id);
    });
    if (images.empty()) {
        if (image_read_traps && from_cpu_read && saw_clean_image &&
            BackStats::Probes(BackStatsSelection::Group::Storage, BackStatsSelection::Level::Medium)) {
            BackStats::Add(BackStats::shared.grp_image_second_reader_empty, 1);
        }
        return;
    }
    std::ranges::sort(images, [this](ImageId lhs, ImageId rhs) {
        return slot_images[lhs].modification_tick < slot_images[rhs].modification_tick;
    });
    for (const ImageId image_id : images) {
        Image& image = slot_images[image_id];
        auto map = runtime.DownloadStagingBuffer(image.unswizzled_size_bytes);
        const auto copies = FullDownloadCopies(image.info);
        image.DownloadMemory(map, copies);
        const auto download_span = ReadDownload(runtime, map, [&] { runtime.Finish(); });
        const auto swizzle = [&] {
            SwizzleImage(*gpu_memory, image.gpu_addr, image.info, copies, download_span, swizzle_data_buffer);
        };
        if (external_guest_write) {
            const auto uniform_write = begin_external_guest_write();
            NoteMappedGuestWriteChecked(*gpu_memory, image.gpu_addr, image.guest_size_bytes, swizzle,
                                        external_guest_write, external_guest_write_fallback);
        } else {
            swizzle();
        }
        // docs/critical-path-study.md 10.234 (GR2-B1), 10.237 (GR2-B3): clear GpuModified only after SwizzleImage
        // writes the final bytes to guest RAM, and mark forced_flushed only for an Owner/Verify CPU read (generic
        // FlushRegion and Blanket must never set forced_flushed here).
        image.flags &= ~ImageFlagBits::GpuModified;
        BumpBlitProofRevokeEpoch();
        DropCollectDownloadsIn(image.cpu_addr, image.guest_size_bytes);
        if (RelocationShaped(image.info)) {
            NoteRelocationGuard(image, GuardCpuRead);
        }
        if (image_read_traps && from_cpu_read) {
            image.info.forced_flushed = true;
        }
    }
}

template <class P>
void TextureCache<P>::ObserveDiscardedRead(DAddr cpu_addr, size_t size) {
    const u64 begin = cpu_addr;
    const u64 end = begin + size;
    discarded_ranges.ForEachTouching(begin, end, [&](const DiscardedRanges::Interval& interval) {
        const u64 from = (std::max)(begin, interval.begin);
        const u64 to = (std::min)(end, interval.end);
        // A range that merged discards of other shapes is described by none of them: every touch is an alarm.
        const bool loses = interval.mixed || DiscardedRanges::LosesOldBytes(from, to, interval.old_shape,
                                                                             interval.new_shape);
        auto& counters = DiscardWatch::counters;
        if (!loses) {
            counters.harmless_reads.fetch_add(1, std::memory_order_relaxed);
            if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) {
                BackStats::Add(BackStats::shared.contained_harmless_reads, 1);
            }
            return;
        }
        const u64 n = counters.cover_alarms.fetch_add(1, std::memory_order_relaxed) + 1;
        if (!DiscardWatch::ShouldLog(n)) {
            return;
        }
        const auto& old_shape = interval.old_shape;
        const auto& new_shape = interval.new_shape;
        LOG_ERROR(HW_GPU,
                  "[ContainedImages] alarm {} (read through the texture cache): {:#x}..{:#x} touches the discarded "
                  "range {:#x}..{:#x}, whose bytes outside the new target's texels were not written back. Last "
                  "discard there: image {}x{} format {} at {:#x} ({}), for a target {}x{} format {} at {:#x} ({}){}. "
                  "EDEN_POLICY=contained_images=keep is the exact behaviour",
                  n, begin, end, interval.begin, interval.end, old_shape.width, old_shape.height,
                  old_shape.format, old_shape.origin, old_shape.modeled ? "layout modeled" : "layout not modeled",
                  new_shape.width, new_shape.height, new_shape.format, new_shape.origin,
                  new_shape.modeled ? "layout modeled" : "layout not modeled",
                  interval.mixed ? "; discards of other shapes were merged into this range" : "");
    });
}

template <class P>
std::optional<VideoCore::RasterizerDownloadArea> TextureCache<P>::GetFlushArea(DAddr cpu_addr,
                                                                               u64 size) {
    std::optional<VideoCore::RasterizerDownloadArea> area{};
    ForEachImageInRegion(cpu_addr, size, [&](ImageId, ImageBase& image) {
        if (False(image.flags & ImageFlagBits::GpuModified)) {
            return;
        }
        if (RelocationShaped(image.info)) {
            NoteRelocationGuard(image, GuardCpuRead);
        }
        if (!area) {
            area.emplace();
            area->start_address = cpu_addr;
            area->end_address = cpu_addr + size;
            area->preemtive = true;
        }
        area->start_address = (std::min)(area->start_address, image.cpu_addr);
        area->end_address = (std::max)(area->end_address, image.cpu_addr_end);
        for (auto image_view_id : image.image_view_ids) {
            auto& image_view = slot_image_views[image_view_id];
            image_view.flags |= ImageViewFlagBits::PreemtiveDownload;
        }
        if (image_read_traps) {
            // docs/critical-path-study.md 10.234 (GR2-B1), 10.237 (GR2-B3): in Owner/Verify, never anticipate
            // download completion via forced_flushed; any downloadable GPU-modified image forces preemtive = false so
            // concurrent readers wait until SwizzleImage clears GpuModified. Non-downloadable images do not force a
            // futile flush loop since DownloadMemory skips them.
            if (IsDownloadable(image)) {
                area->preemtive = false;
            }
        } else {
            area->preemtive &= image.info.forced_flushed;
            image.info.forced_flushed = true;
        }
    });
    if (area && !area->preemtive) {
        area->found = VideoCore::FlushFound::Image; // docs/critical-path-study.md 10.164 (verify)
    }
    return area;
}

template <class P>
void TextureCache<P>::UnmapMemory(DAddr cpu_addr, size_t size) {
    BumpBlitProofRevokeEpoch();
    if (confirmed_gpu_images_active) [[unlikely]] {
        confirmed_gpu_images.EvictRange(cpu_addr, size);
    }
    boost::container::small_vector<ImageId, 16> deleted_images;
    ForEachImageInRegion(cpu_addr, size, [&](ImageId id, Image&) { deleted_images.push_back(id); });
    for (const ImageId id : deleted_images) {
        Image& image = slot_images[id];
        if (True(image.flags & ImageFlagBits::Tracked)) {
            UntrackImage(image, id);
        }
        UnregisterImage(id);
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) { // who deleted: [4] is read by the full P8 line only
            delete_path_stats = ResolveStats::DeleteUnmap;
        }
        // PD2-E5-T1: this thread (a CPU core, or the control thread at shutdown) does not own the scheduler.
        DeleteImage(id, false, FramebufferRemoval::Defer);
    }
    // The only way out of the record of discarded images (7.10.18): what is unmapped can no longer be read.
    if (discarded_ranges.Remove(cpu_addr, cpu_addr + size)) {
        DiscardWatch::Publish(discarded_ranges);
    }
}

template <class P>
void TextureCache<P>::UnmapGPUMemory(size_t as_id, GPUVAddr gpu_addr, size_t size) {
    BumpBlitProofRevokeEpoch();
    if (confirmed_gpu_images_active) [[unlikely]] {
        confirmed_gpu_images.EvictGpuRange(as_id, gpu_addr, size);
    }
    boost::container::small_vector<ImageId, 16> deleted_images;
    ForEachImageInRegionGPU(as_id, gpu_addr, size,
                            [&](ImageId id, Image&) { deleted_images.push_back(id); });
    for (const ImageId id : deleted_images) {
        Image& image = slot_images[id];
        const bool is_sparse_image =
            image.info.is_sparse || True(image.flags & ImageFlagBits::Sparse);
        const bool partial_remap =
            is_sparse_image && False(image.flags & ImageFlagBits::Remapped) &&
            size < image.guest_size_bytes &&
            !(gpu_addr <= image.gpu_addr &&
              gpu_addr + size >= image.gpu_addr + image.guest_size_bytes);
        if (partial_remap && UploadsByLayer(image)) {
            // Switch 2 sparse terrain arrays stream individual tiles via NativeRemap: update only
            // the affected layers in-place instead of destroying and recreating the whole array.
            MarkLayersWrittenGpu(image, gpu_addr, size);
            if (confirmed_gpu_images_active) [[unlikely]] {
                confirmed_gpu_images.EvictImage(id.Value());
            }
            ++sparse_partial_remaps;
            static Common::LogBudget remap_log_budget;
            if (const auto note = remap_log_budget.Next(); note.log) {
                LOG_INFO(HW_GPU,
                         "In-place sparse layer remap on image {:#x} ({}x{}x{}, remap "
                         "{:#x}+{:#x}); total partial remaps={}",
                         image.gpu_addr, image.info.size.width, image.info.size.height,
                         image.info.resources.layers, gpu_addr, size, sparse_partial_remaps);
            }
            continue;
        }
        if (partial_remap && image.guest_size_bytes >= 16_MiB &&
            False(image.flags & ImageFlagBits::Converted) && image.info.resources.layers == 1) {
            if (False(image.flags & ImageFlagBits::CpuModified)) {
                image.flags |= ImageFlagBits::CpuModified;
                ++bank_generation;
            }
            if (confirmed_gpu_images_active) [[unlikely]] {
                confirmed_gpu_images.EvictImage(id.Value());
            }
            ++sparse_partial_remaps;
            static Common::LogBudget remap_log_budget;
            if (const auto note = remap_log_budget.Next(); note.log) {
                LOG_INFO(HW_GPU,
                         "In-place sparse single-layer remap on image {:#x} ({}x{}, remap "
                         "{:#x}+{:#x}); total partial remaps={}",
                         image.gpu_addr, image.info.size.width, image.info.size.height, gpu_addr,
                         size, sparse_partial_remaps);
            }
            continue;
        }
        image.dirty_layers.clear();
        image.last_upload_hash.reset();
        image.layer_upload_hashes.clear();
        if (False(image.flags & ImageFlagBits::CpuModified)) {
            image.flags |= ImageFlagBits::CpuModified;
            ++bank_generation;
        }
        if (True(image.flags & ImageFlagBits::Tracked)) {
            UntrackImage(image, id);
        }
        if (confirmed_gpu_images_active) [[unlikely]] {
            confirmed_gpu_images.EvictImage(id.Value());
        }
        if (True(image.flags & ImageFlagBits::Remapped)) {
            continue;
        }
        image.flags |= ImageFlagBits::Remapped;
    }
}

template <class P>
bool TextureCache<P>::BlitImage(const Tegra::Engines::Fermi2D::Surface& dst,
                                const Tegra::Engines::Fermi2D::Surface& src,
                                const Tegra::Engines::Fermi2D::Config& copy) {
    const auto result = GetBlitImages(dst, src, copy);
    if (!result) {
        return false;
    }
    const BlitImages images = *result;
    const ImageId dst_id = images.dst_id;
    const ImageId src_id = images.src_id;

    PrepareImage(src_id, false, false);
    PrepareImage(dst_id, true, false);

    Image& dst_image = slot_images[dst_id];
    Image& src_image = slot_images[src_id];
    bool is_src_rescaled = True(src_image.flags & ImageFlagBits::Rescaled);
    bool is_dst_rescaled = True(dst_image.flags & ImageFlagBits::Rescaled);

    const bool is_resolve = src_image.info.num_samples != 1 && dst_image.info.num_samples == 1;
    if (is_src_rescaled != is_dst_rescaled) {
        if (ImageCanRescale(src_image)) {
            ScaleUp(src_image);
            is_src_rescaled = True(src_image.flags & ImageFlagBits::Rescaled);
            if (is_resolve) {
                dst_image.info.rescaleable = true;
                for (const auto& alias : dst_image.aliased_images) {
                    Image& other_image = slot_images[alias.id];
                    other_image.info.rescaleable = true;
                }
            }
        }
        if (ImageCanRescale(dst_image)) {
            ScaleUp(dst_image);
            is_dst_rescaled = True(dst_image.flags & ImageFlagBits::Rescaled);
        }
    }
    if (is_resolve && (is_src_rescaled != is_dst_rescaled)) {
        // A resolve requires both images to be the same dimensions. Resize down if needed.
        ScaleDown(src_image);
        ScaleDown(dst_image);
        is_src_rescaled = True(src_image.flags & ImageFlagBits::Rescaled);
        is_dst_rescaled = True(dst_image.flags & ImageFlagBits::Rescaled);
    }
    const auto& resolution = Settings::values.resolution_info;
    const auto scale_region = [&](Region2D& region) {
        region.start.x = resolution.ScaleUp(region.start.x);
        region.start.y = resolution.ScaleUp(region.start.y);
        region.end.x = resolution.ScaleUp(region.end.x);
        region.end.y = resolution.ScaleUp(region.end.y);
    };

    // TODO: Deduplicate
    const std::optional src_base = src_image.TryFindBase(src.Address());
    const SubresourceRange src_range{.base = src_base.value(), .extent = {1, 1}};
    const ImageViewInfo src_view_info(ImageViewType::e2D, images.src_format, src_range);
    const auto [src_framebuffer_id, src_view_id] = RenderTargetFromImage(src_id, src_view_info);
    const auto [src_samples_x, src_samples_y] = SamplesLog2(src_image.info.num_samples);
    Region2D src_region{
        Offset2D{.x = copy.src_x0 >> src_samples_x, .y = copy.src_y0 >> src_samples_y},
        Offset2D{.x = copy.src_x1 >> src_samples_x, .y = copy.src_y1 >> src_samples_y},
    };
    if (is_src_rescaled) {
        scale_region(src_region);
    }

    const std::optional dst_base = dst_image.TryFindBase(dst.Address());
    const SubresourceRange dst_range{.base = dst_base.value(), .extent = {1, 1}};
    const ImageViewInfo dst_view_info(ImageViewType::e2D, images.dst_format, dst_range);
    const auto [dst_framebuffer_id, dst_view_id] = RenderTargetFromImage(dst_id, dst_view_info);
    const auto [dst_samples_x, dst_samples_y] = SamplesLog2(dst_image.info.num_samples);
    Region2D dst_region{
        Offset2D{.x = copy.dst_x0 >> dst_samples_x, .y = copy.dst_y0 >> dst_samples_y},
        Offset2D{.x = copy.dst_x1 >> dst_samples_x, .y = copy.dst_y1 >> dst_samples_y},
    };
    if (is_dst_rescaled) {
        scale_region(dst_region);
    }

    // Always call this after src_framebuffer_id was queried, as the address might be invalidated.
    Framebuffer* const dst_framebuffer = &slot_framebuffers[dst_framebuffer_id];
    if constexpr (FRAMEBUFFER_BLITS) {
        // OpenGL blits from framebuffers, not images
        Framebuffer* const src_framebuffer = &slot_framebuffers[src_framebuffer_id];
        runtime.BlitFramebuffer(dst_framebuffer, src_framebuffer, dst_region, src_region,
                                copy.filter, copy.operation);
    } else {
        // Vulkan can blit images, but it lacks format reinterpretations
        // Provide a framebuffer in case it's necessary
        ImageView& dst_view = slot_image_views[dst_view_id];
        ImageView& src_view = slot_image_views[src_view_id];
        runtime.BlitImage(dst_framebuffer, dst_view, src_view, dst_region, src_region, copy.filter,
                          copy.operation);
    }
    return true;
}

template <class P>
std::pair<typename P::ImageView*, bool> TextureCache<P>::TryFindFramebufferImageView(
    const Tegra::FramebufferConfig& config, DAddr cpu_addr) {
    // TODO: Properly implement this
    const auto it = page_table.find(cpu_addr >> YUZU_PAGEBITS);
    if (it == page_table.end()) {
        return {};
    }
    const auto view_format = [&]() {
        switch (config.pixel_format) {
        case Service::android::PixelFormat::Rgb565:
            return PixelFormat::R5G6B5_UNORM;
        case Service::android::PixelFormat::Bgra8888:
            return PixelFormat::B8G8R8A8_UNORM;
        case Service::android::PixelFormat::Rgba1010102:
            return PixelFormat::A2B10G10R10_UNORM;
        default:
            return PixelFormat::A8B8G8R8_UNORM;
        }
    }();

    const auto& image_map_ids = it->second;
    boost::container::small_vector<ImageId, 4> valid_image_ids;
    for (const ImageMapId map_id : image_map_ids) {
        const ImageMapView& map = slot_map_views[map_id];
        const ImageBase& image = slot_images[map.image_id];
        if (image.cpu_addr != cpu_addr) {
            continue;
        }
        if (image.image_view_ids.empty()) {
            continue;
        }
        if (!VideoCore::Surface::IsViewCompatible(image.info.format, view_format, false, true)) {
            continue;
        }
        valid_image_ids.push_back(map.image_id);
    }

    const auto GetImageViewForFramebuffer = [&](ImageId image_id) {
        ImageViewInfo info{ImageViewType::e2D, view_format};
        if (config.blending == Tegra::BlendMode::Opaque) {
            info.x_source = static_cast<u8>(SwizzleSource::R);
            info.y_source = static_cast<u8>(SwizzleSource::G);
            info.z_source = static_cast<u8>(SwizzleSource::B);
            info.w_source = static_cast<u8>(SwizzleSource::OneFloat);
        }
        return std::make_pair(&slot_image_views[FindOrEmplaceImageView(image_id, info)],
                              slot_images[image_id].IsRescaled());
    };

    ImageId selected_id{};
    if (!valid_image_ids.empty()) {
        selected_id = *std::ranges::max_element(valid_image_ids, [&](auto a, auto b) {
            return slot_images[a].modification_tick < slot_images[b].modification_tick;
        });
    }

    if (selected_id) {
        return GetImageViewForFramebuffer(selected_id);
    }

    return {};
}

template <class P>
bool TextureCache<P>::HasUncommittedFlushes() const noexcept {
    return !uncommitted_downloads.empty();
}

template <class P>
bool TextureCache<P>::ShouldWaitAsyncFlushes() const noexcept {
    return !committed_downloads.empty() && !committed_downloads.front().empty();
}

template <class P>
void TextureCache<P>::CommitAsyncFlushes() {
    VideoCommon::LotCensus::NoteCommit(VideoCommon::LotCensus::Lot::Texture, !uncommitted_downloads.empty()); // EDEN_LOT_CENSUS (SB1)
    // This is intentionally passing the value by copy
    if constexpr (IMPLEMENTS_ASYNC_DOWNLOADS) {
        auto& download_ids = uncommitted_downloads;
        DeduplicatePendingImageDownloads(download_ids, slot_images);
        if (download_ids.empty()) {
            committed_downloads.emplace_back(std::move(uncommitted_downloads));
            uncommitted_downloads.clear();
            has_uncommitted_downloads.store(false, std::memory_order_release);
            async_buffers.emplace_back(std::move(uncommitted_async_buffers));
            uncommitted_async_buffers.clear();
            return;
        }
        size_t total_size_bytes = 0;
        size_t last_async_buffer_id = uncommitted_async_buffers.size();
        bool any_none_dma = false;
        for (PendingDownload& download_info : download_ids) {
            if (download_info.is_swizzle) {
                total_size_bytes +=
                    Common::AlignUp(download_info.GetImage(slot_images).unswizzled_size_bytes, 64);
                any_none_dma = true;
                download_info.async_buffer_id = last_async_buffer_id;
            }
        }

        if (any_none_dma) {
            auto download_map = runtime.DownloadStagingBuffer(total_size_bytes, true);
            for (const PendingDownload& download_info : download_ids) {
                if (download_info.is_swizzle) {
                    Image& image = download_info.GetImage(slot_images);
                    const auto copies = FullDownloadCopies(image.info);
                    image.DownloadMemory(download_map, copies);
                    download_map.offset += Common::AlignUp(image.unswizzled_size_bytes, 64);
                }
            }
            uncommitted_async_buffers.emplace_back(download_map);
        }

        async_buffers.emplace_back(std::move(uncommitted_async_buffers));
        uncommitted_async_buffers.clear();
    }
    committed_downloads.emplace_back(std::move(uncommitted_downloads));
    uncommitted_downloads.clear();
    has_uncommitted_downloads.store(false, std::memory_order_release);
}

template <class P>
template <class NoteGuestWrite, class Fallback>
void TextureCache<P>::PopAsyncFlushes(NoteGuestWrite&& note_guest_write, Fallback&& fallback) {
    if (committed_downloads.empty()) {
        return;
    }
    if constexpr (IMPLEMENTS_ASYNC_DOWNLOADS) {
        const auto& download_ids = committed_downloads.front();
        if (download_ids.empty()) {
            committed_downloads.pop_front();
            async_buffers.pop_front();
            return;
        }
        auto download_map = std::move(async_buffers.front());
        // The fence has completed; invalidate once per staging, including buffer downloads.
        for (auto& download_buffer : download_map) {
            ReadDownload(runtime, download_buffer, [] {});
        }
        for (size_t i = download_ids.size(); i > 0; i--) {
            auto& download_info = download_ids[i - 1];
            auto& download_buffer = download_map[download_info.async_buffer_id];
            if (download_info.is_swizzle) {
                const ImageBase& image = download_info.GetImage(slot_images);
                const auto copies = FullDownloadCopies(image.info);
                download_buffer.offset -= Common::AlignUp(image.unswizzled_size_bytes, 64);
                std::span<u8> download_span =
                    download_buffer.mapped_span.subspan(download_buffer.offset);
                NoteMappedGuestWriteChecked(
                    *gpu_memory, image.gpu_addr, image.guest_size_bytes,
                    [&] {
                        SwizzleImage(*gpu_memory, image.gpu_addr, image.info, copies, download_span,
                                     swizzle_data_buffer);
                    },
                    note_guest_write, fallback);
                DropCollectDownloadsIn(image.cpu_addr, image.guest_size_bytes);
                if (BackStats::Enabled()) {
                    BackStats::Add(BackStats::shared.delivered_image_guest_bytes_total, image.guest_size_bytes); // D5, a ceiling
                }
            } else {
                const BufferDownload& buffer_info = slot_buffer_downloads[download_info.object_id];
                std::span<u8> download_span =
                    download_buffer.mapped_span.subspan(download_buffer.offset);
                // The store reports the device addresses it used, even if a later page is remapped.
                const u64 generation = gpu_memory->CommandMapGeneration();
                gpu_memory->WriteBlockUnsafe(buffer_info.address, download_span.data(), buffer_info.size,
                                             note_guest_write);
                if (!RenderPages::GuardStable(generation, gpu_memory->CommandMapGeneration())) {
                    fallback();
                }
                if (BackStats::Enabled()) {
                    BackStats::Add(BackStats::shared.delivered_buffer_bytes_total, buffer_info.size); // D5
                }
                slot_buffer_downloads.erase(download_info.object_id);
            }
        }
        for (auto& download_buffer : download_map) {
            async_buffers_death_ring.emplace_back(download_buffer);
        }
        committed_downloads.pop_front();
        async_buffers.pop_front();
    } else {
        const auto& download_ids = committed_downloads.front();
        if (download_ids.empty()) {
            committed_downloads.pop_front();
            return;
        }
        size_t total_size_bytes = 0;
        for (const PendingDownload& download_info : download_ids) {
            if (download_info.is_swizzle) {
                total_size_bytes += download_info.GetImage(slot_images).unswizzled_size_bytes;
            }
        }
        auto download_map = runtime.DownloadStagingBuffer(total_size_bytes);
        const size_t original_offset = download_map.offset;
        for (const PendingDownload& download_info : download_ids) {
            if (!download_info.is_swizzle) {
                continue;
            }
            Image& image = download_info.GetImage(slot_images);
            const auto copies = FullDownloadCopies(image.info);
            image.DownloadMemory(download_map, copies);
            download_map.offset += image.unswizzled_size_bytes;
        }
        // Wait for downloads to finish
        std::span<u8> download_span = ReadDownload(
            runtime, download_map, [&] { runtime.Finish(); });
        download_map.offset = original_offset;
        for (const PendingDownload& download_info : download_ids) {
            if (!download_info.is_swizzle) {
                continue;
            }
            const ImageBase& image = download_info.GetImage(slot_images);
            const auto copies = FullDownloadCopies(image.info);
            NoteMappedGuestWriteChecked(
                *gpu_memory, image.gpu_addr, image.guest_size_bytes,
                [&] {
                    SwizzleImage(*gpu_memory, image.gpu_addr, image.info, copies, download_span,
                                 swizzle_data_buffer);
                },
                note_guest_write, fallback);
            download_map.offset += image.unswizzled_size_bytes;
            download_span = download_span.subspan(image.unswizzled_size_bytes);
        }
        committed_downloads.pop_front();
    }
}

template <class P>
ImageId TextureCache<P>::DmaImageId(const Tegra::DMA::ImageOperand& operand, bool is_upload) {
    const ImageInfo dst_info(operand);
    const ImageId dst_id = FindDMAImage(dst_info, operand.address);
    if (!dst_id) {
        return NULL_IMAGE_ID;
    }
    auto& image = slot_images[dst_id];
    if (False(image.flags & ImageFlagBits::GpuModified)) {
        // No need to waste time on an image that's synced with guest
        return NULL_IMAGE_ID;
    }
    if (image.info.type == ImageType::e3D || image.host_level_offset != 0) {
        // Don't accelerate 3D or level-trimmed images.
        return NULL_IMAGE_ID;
    }
    if (!is_upload && !image.info.dma_downloaded) {
        // Force a full sync.
        image.info.dma_downloaded = true;
        return NULL_IMAGE_ID;
    }
    const auto base = image.TryFindBase(operand.address);
    if (!base) {
        return NULL_IMAGE_ID;
    }
    return dst_id;
}

template <class P>
bool TextureCache<P>::IsRescaling() const noexcept {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcIsRescaling);
    return is_rescaling;
}

template <class P>
bool TextureCache<P>::IsRescaling(const ImageViewBase& image_view) const noexcept {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcIsRescaling);
    if (image_view.type == ImageViewType::Buffer) {
        return false;
    }
    const ImageBase& image = slot_images[image_view.image_id];
    return True(image.flags & ImageFlagBits::Rescaled);
}

template <class P>
bool TextureCache<P>::HasImageInRegion(DAddr addr, size_t size) {
    bool found = false;
    ForEachImageInRegion(addr, size, [&found](ImageId, ImageBase&) {
        found = true;
        return true;
    });
    return found;
}

template <class P>
bool TextureCache<P>::IsRegionGpuModified(DAddr addr, size_t size) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcIsRegionGpuModified);
    bool is_modified = false;
    ForEachImageInRegion(addr, size, [&is_modified](ImageId, ImageBase& image) {
        if (False(image.flags & ImageFlagBits::GpuModified)) {
            return false;
        }
        is_modified = true;
        return true;
    });
    return is_modified;
}

template <class P>
std::pair<typename TextureCache<P>::Image*, BufferImageCopy> TextureCache<P>::DmaBufferImageCopy(
    const Tegra::DMA::ImageCopy& copy_info, const Tegra::DMA::BufferOperand& buffer_operand,
    const Tegra::DMA::ImageOperand& image_operand, ImageId image_id, bool modifies_image) {
    const auto [level, base] = PrepareDmaImage(image_id, image_operand.address, modifies_image);
    auto* image = &slot_images[image_id];
    const u32 buffer_size = static_cast<u32>(buffer_operand.pitch * buffer_operand.height);
    const u32 bpp = VideoCore::Surface::BytesPerBlock(image->info.format);
    const auto convert = [old_bpp = image_operand.bytes_per_pixel, bpp](u32 value) {
        return (old_bpp * value) / bpp;
    };
    const u32 base_x = convert(image_operand.params.origin.x.Value());
    const u32 base_y = image_operand.params.origin.y.Value();
    const u32 length_x = convert(copy_info.length_x);
    const u32 length_y = copy_info.length_y;

    const BufferImageCopy copy{
        .buffer_offset = 0,
        .buffer_size = buffer_size,
        .buffer_row_length = convert(buffer_operand.pitch),
        .buffer_image_height = buffer_operand.height,
        .image_subresource =
            {
                .base_level = static_cast<s32>(level),
                .base_layer = static_cast<s32>(base),
                .num_layers = 1,
            },
        .image_offset =
            {
                .x = static_cast<s32>(base_x),
                .y = static_cast<s32>(base_y),
                .z = 0,
            },
        .image_extent =
            {
                .width = length_x,
                .height = length_y,
                .depth = 1,
            },
    };
    return {image, copy};
}

template <class P>
void TextureCache<P>::DownloadImageIntoBuffer(typename TextureCache<P>::Image* image,
                                              typename TextureCache<P>::BufferType buffer,
                                              size_t buffer_offset,
                                              std::span<const VideoCommon::BufferImageCopy> copies,
                                              GPUVAddr address, size_t size) {
    if constexpr (IMPLEMENTS_ASYNC_DOWNLOADS) {
        const BufferDownload new_buffer_download{address, size};
        auto slot = slot_buffer_downloads.insert(new_buffer_download);
        const PendingDownload new_download{false, uncommitted_async_buffers.size(), slot};
        uncommitted_downloads.emplace_back(new_download);
        has_uncommitted_downloads.store(true, std::memory_order_release);
        VideoCommon::LotCensus::NoteAdd(VideoCommon::LotCensus::Lot::Texture); // EDEN_LOT_CENSUS (SB1)
        auto download_map = runtime.DownloadStagingBuffer(size, true);
        uncommitted_async_buffers.emplace_back(download_map);
        std::array buffers{
            buffer,
            download_map.buffer,
        };
        std::array<size_t, 2> buffer_offsets{
            buffer_offset,
            download_map.offset,
        };
        image->DownloadMemory(buffers, buffer_offsets, copies);
    } else {
        image->DownloadMemory(buffer, buffer_offset, copies);
    }
}

template <class P>
void TextureCache<P>::RefreshContents(Image& image, ImageId image_id) {
    if (False(image.flags & ImageFlagBits::CpuModified)) {
        // Only upload modified images
        return;
    }

    // docs/draw-path-plan.md 20.1: the pages stop being quiet before the contents are read from guest memory below.
    ArmQuietPages(image_id, image);
    image.flags &= ~ImageFlagBits::CpuModified;
    // Statistics (P8): from here on the refresh does work. The test above is the path of a hit and has no stamp.
    const ResolveStats::Scope scope{ResolveStats::Upload};

    if (False(image.flags & ImageFlagBits::Tracked)) {
        TrackImage(image, image_id);
    }

    if (image.info.num_samples > 1 && !runtime.CanUploadMSAA()) {
        LOG_WARNING(HW_GPU, "MSAA image uploads are not implemented");
        runtime.TransitionImageLayout(image);
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) {
            BackStats::Add(BackStats::shared.image_upload_unhashed_n, 1);
        }
        return;
    }
    if (True(image.flags & ImageFlagBits::AsynchronousDecode)) {
        QueueAsyncDecode(image, image_id);
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) {
            BackStats::Add(BackStats::shared.image_upload_unhashed_n, 1);
        }
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Upload, VideoCommon::BackStatsSelection::Level::Full)) {
            if (IsPixelFormatASTC(image.info.format)) {
                BackStats::Add(BackStats::shared.astc_cpu_conversions, 1);
            }
        }
        return;
    }

    const bool gpu_unswizzle_enabled = Settings::values.gpu_unswizzle_enabled.GetValue();

    if (gpu_unswizzle_enabled &&
        IsPixelFormatBCn(image.info.format) &&
        image.info.type == ImageType::e3D &&
        image.info.resources.levels == 1 &&
        image.info.resources.layers == 1 &&
        MapSizeBytes(image) >= gpu_unswizzle_maxsize &&
        False(image.flags & ImageFlagBits::GpuModified)) {

        QueueAsyncUnswizzle(image, image_id);
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) {
            BackStats::Add(BackStats::shared.image_upload_unhashed_n, 1);
        }
        return;
    }
    // Inventory 7.11.12, item 5: the route of this upload. An image on the GPU ASTC transcode route needs its
    // temporary before the guest bytes are read; without one this upload is the CPU's, whole: a staging buffer of the
    // converted size and the non-accelerated branch. Decided here, before the staging size, because MapSizeBytes would
    // size it by the image's flag. The reservation is consumed by AccelerateImageUpload below, in this same call.
    bool accelerated = True(image.flags & ImageFlagBits::AcceleratedUpload);
    if constexpr (requires { runtime.ReserveAstcTranscode(image); }) {
        if (accelerated && !runtime.ReserveAstcTranscode(image)) {
            accelerated = false;
        }
    }
    // D2 (docs/ocarina-walk-design.md 12): the upload's CPU time on this thread, noted when it ends.
    const bool timed = frame_stats_recorder != nullptr && BackStats::Enabled();
    const auto upload_start = timed ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const auto upload = [&](auto& staging) {
        UploadImageContents(image, staging, accelerated);
        if constexpr (requires { runtime.CheckAstcTranscodeConsumed(); }) {
            runtime.CheckAstcTranscodeConsumed();
        }
        runtime.InsertUploadMemoryBarrier();
    };
    const bool upload_by_layer =
        UploadsByLayer(image) ||
        (!accelerated && False(image.flags & ImageFlagBits::Converted) &&
         image.host_level_offset != 0);
    if (upload_by_layer) {
        if (!accelerated) {
            runtime.TransitionImageLayout(image);
        }
        UploadCompactLayers(
            image.dirty_layers, static_cast<u32>(image.info.resources.layers),
            [&image] {
                return True(image.flags & ImageFlagBits::CpuModified) && image.dirty_layers.empty();
            },
            [&](std::span<const u32> layers) { UploadLayers(image, layers, accelerated); });
        if constexpr (requires { runtime.CheckAstcTranscodeConsumed(); }) {
            runtime.CheckAstcTranscodeConsumed();
        }
        runtime.InsertUploadMemoryBarrier();
        if (timed) {
            frame_stats_recorder->NoteWork(
                FrameStats::WorkKind::ImageUpload,
                static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                     std::chrono::steady_clock::now() - upload_start)
                                     .count()));
        }
        return;
    }
    if (!accelerated && False(image.flags & ImageFlagBits::Converted) &&
        image.host_level_offset == 0 && image.info.resources.layers == 1 &&
        image.guest_size_bytes >= 16_MiB) {
        // Large single-layer plain CPU images can be repeatedly marked dirty by unrelated writes
        // to overlapping pages or sparse tile remaps while their texel bytes are unchanged.
        // Every GPU write path (MarkModification, CopyImage, PrepareImage(invalidate), ScaleUp/Down)
        // clears last_upload_hash, so a match guarantees host contents are already identical.
        ResolveStats::UploadTimer timer;
        const bool is_sparse = image.info.is_sparse || True(image.flags & ImageFlagBits::Sparse);
        if (is_sparse && image.info.type == ImageType::e2D &&
            gpu_memory->GetSubmappedRange(image.gpu_addr, image.guest_size_bytes).empty()) {
            if (image.last_upload_hash && image.last_upload_hash->unmapped_zero) {
                ++identical_upload_skips;
                identical_upload_skipped_bytes += image.guest_size_bytes;
                static Common::LogBudget skip_log_budget;
                if (const auto note = skip_log_budget.Next(); note.log) {
                    LOG_INFO(HW_GPU,
                             "Skipped unmapped sparse zero image upload at {:#x} ({}x{}, {} MiB); "
                             "total skips={} ({} MiB)",
                             image.gpu_addr, image.info.size.width, image.info.size.height,
                             image.guest_size_bytes >> 20, identical_upload_skips,
                             identical_upload_skipped_bytes >> 20);
                }
                if (timed) {
                    frame_stats_recorder->NoteWork(
                        FrameStats::WorkKind::ImageUpload,
                        static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                             std::chrono::steady_clock::now() - upload_start)
                                             .count()));
                }
                return;
            }
            image.last_upload_hash.reset();
            const auto zero_upload = [&](auto& staging) {
                std::memset(staging.mapped_span.data(), 0, staging.mapped_span.size_bytes());
                const auto copies = MakeHostLayerUploadCopies(image.info, 0);
                image.UploadMemory(staging, copies);
                runtime.InsertUploadMemoryBarrier();
            };
            if constexpr (P::DEFERRED_UPLOAD_STAGING) {
                DeferredUploadStaging<Runtime> staging{runtime, MapSizeBytes(image, false)};
                zero_upload(staging.Get());
            } else {
                auto staging = runtime.UploadStagingBuffer(MapSizeBytes(image, false));
                zero_upload(staging);
            }
            image.last_upload_hash = ImageBase::UploadContentHash{{}, true};
            if (timed) {
                frame_stats_recorder->NoteWork(
                    FrameStats::WorkKind::ImageUpload,
                    static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                         std::chrono::steady_clock::now() - upload_start)
                                         .count()));
            }
            return;
        }
        Tegra::Memory::GpuGuestMemory<u8, Tegra::Memory::GuestMemoryFlags::UnsafeRead> swizzle_data(
            *gpu_memory, image.gpu_addr, image.guest_size_bytes, &swizzle_data_buffer);
        timer.Mark(ResolveStats::StageRead);
        const auto guest_span = std::span<const u8>(swizzle_data.data(), swizzle_data.size());
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures,
                              VideoCommon::BackStatsSelection::Level::Full)) {
            NoteUploadForStats(image, guest_span);
        }
        const u128 content_hash = Common::CityHash128(
            reinterpret_cast<const char*>(guest_span.data()), guest_span.size());
        timer.Mark(ResolveStats::StageHash);
        if (image.last_upload_hash && !image.last_upload_hash->unmapped_zero &&
            image.last_upload_hash->hash == content_hash) {
            ++identical_upload_skips;
            identical_upload_skipped_bytes += image.guest_size_bytes;
            static Common::LogBudget skip_log_budget;
            if (const auto note = skip_log_budget.Next(); note.log) {
                LOG_INFO(HW_GPU,
                         "Skipped identical large image upload at {:#x} ({}x{}, {} MiB); "
                         "total skips={} ({} MiB)",
                         image.gpu_addr, image.info.size.width, image.info.size.height,
                         image.guest_size_bytes >> 20, identical_upload_skips,
                         identical_upload_skipped_bytes >> 20);
            }
            NoteUploadCostForStats(image, timer);
            if (timed) {
                frame_stats_recorder->NoteWork(
                    FrameStats::WorkKind::ImageUpload,
                    static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                         std::chrono::steady_clock::now() - upload_start)
                                         .count()));
            }
            return;
        }
        image.last_upload_hash.reset();
        const auto finish_upload = [&](auto& staging) {
            const auto copies = UnswizzleImage(*gpu_memory, image.gpu_addr, image.info,
                                               swizzle_data, staging.mapped_span);
            timer.Mark(ResolveStats::StageUnswizzle);
            image.UploadMemory(staging, copies);
            timer.Mark(ResolveStats::StageCommand);
            NoteUploadCostForStats(image, timer);
            runtime.InsertUploadMemoryBarrier();
        };
        if constexpr (P::DEFERRED_UPLOAD_STAGING) {
            DeferredUploadStaging<Runtime> staging{runtime, MapSizeBytes(image, false)};
            finish_upload(staging.Get());
        } else {
            auto staging = runtime.UploadStagingBuffer(MapSizeBytes(image, false));
            finish_upload(staging);
        }
        image.last_upload_hash = ImageBase::UploadContentHash{content_hash, false};
        if (timed) {
            frame_stats_recorder->NoteWork(
                FrameStats::WorkKind::ImageUpload,
                static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                     std::chrono::steady_clock::now() - upload_start)
                                     .count()));
        }
        return;
    }
    if constexpr (P::DEFERRED_UPLOAD_STAGING) {
        // Inventory 7.11-B4: held from before the guest read until after its last recorded use (the guard gives it
        // back when this scope ends, exceptions included), so a GPU wait inside the read cannot free it early.
        DeferredUploadStaging<Runtime> staging{runtime, MapSizeBytes(image, accelerated)};
        upload(staging.Get());
    } else {
        auto staging = runtime.UploadStagingBuffer(MapSizeBytes(image, accelerated));
        upload(staging);
    }
    if (timed) {
        frame_stats_recorder->NoteWork(FrameStats::WorkKind::ImageUpload,
                                       static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                                            std::chrono::steady_clock::now() - upload_start)
                                                            .count()));
    }
}

template <class P>
bool TextureCache<P>::UploadsByLayer(const Image& image) const noexcept {
    // Ported from zortos293/lichii nx2 (9928505, cee208f) and extended to sparse 2D color arrays:
    // large 2D color arrays whose layers occupy separate GPU ranges only need dirty layers uploaded,
    // in <= 32 MiB staging chunks.
    if (image.info.type != ImageType::e2D || image.info.resources.layers <= 1 ||
        image.info.num_samples != 1 || image.info.size.depth != 1 ||
        image.info.layer_stride == 0 ||
        True(image.flags & (ImageFlagBits::Remapped | ImageFlagBits::Converted |
                            ImageFlagBits::AsynchronousDecode | ImageFlagBits::Rescaled)) ||
        GetFormatType(image.info.format) != SurfaceType::ColorTexture ||
        image.info.layer_stride != CalculateLayerStride(image.info)) {
        return false;
    }
    if (True(image.flags & ImageFlagBits::AcceleratedUpload)) {
        if constexpr (requires {
                          runtime.CanAccelerateImageUploadLayers(image);
                          &Runtime::AccelerateImageUploadLayers;
                      }) {
            return runtime.CanAccelerateImageUploadLayers(image) &&
                   (image.host_level_offset != 0 || image.guest_size_bytes >= 64_MiB);
        } else {
            return false;
        }
    }
    return image.host_level_offset != 0 || image.guest_size_bytes >= 32_MiB;
}

template <class P>
void TextureCache<P>::MarkLayersWrittenGpu(Image& image, GPUVAddr gpu_addr, size_t size) {
    if (True(image.flags & ImageFlagBits::CpuModified) && image.dirty_layers.empty()) {
        return; // Whole image is already marked dirty
    }
    const u32 layers = static_cast<u32>(image.info.resources.layers);
    if (False(image.flags & ImageFlagBits::CpuModified)) {
        image.flags |= ImageFlagBits::CpuModified;
        ++bank_generation;
        image.dirty_layers.assign(Common::DivCeil(layers, 64U), 0);
    }
    const u64 begin = (std::max<u64>)(gpu_addr, image.gpu_addr) - image.gpu_addr;
    const u64 end =
        (std::min<u64>)(u64{gpu_addr} + size, image.gpu_addr + image.guest_size_bytes) -
        image.gpu_addr;
    const u64 stride = image.info.layer_stride;
    if (end <= begin || stride == 0) {
        return;
    }
    const u32 last = (std::min)(static_cast<u32>((end - 1) / stride), layers - 1);
    for (u32 layer = static_cast<u32>(begin / stride); layer <= last; ++layer) {
        image.dirty_layers[layer / 64] |= u64{1} << (layer % 64);
    }
}

template <class P>
void TextureCache<P>::MarkLayersWritten(ImageId image_id, Image& image, DAddr cpu_addr,
                                        size_t size) {
    if (True(image.flags & ImageFlagBits::CpuModified) && image.dirty_layers.empty()) {
        return; // Whole image is already marked dirty
    }
    if (True(image.flags & ImageFlagBits::Sparse)) {
        const auto it = sparse_views.find(image_id);
        if (it == sparse_views.end()) {
            image.dirty_layers.clear();
            if (False(image.flags & ImageFlagBits::CpuModified)) {
                image.flags |= ImageFlagBits::CpuModified;
                ++bank_generation;
            }
            return;
        }
        for (const ImageMapId map_id : it->second) {
            const ImageMapView& map = slot_map_views[map_id];
            if (!map.Overlaps(cpu_addr, size)) {
                continue;
            }
            const u64 ov_begin = (std::max<u64>)(cpu_addr, map.cpu_addr);
            const u64 ov_end = (std::min<u64>)(u64{cpu_addr} + size, map.cpu_addr + map.size);
            if (ov_end > ov_begin) {
                const GPUVAddr gpu_begin = map.gpu_addr + (ov_begin - map.cpu_addr);
                MarkLayersWrittenGpu(image, gpu_begin, static_cast<size_t>(ov_end - ov_begin));
            }
        }
        return;
    }
    const u32 layers = static_cast<u32>(image.info.resources.layers);
    if (False(image.flags & ImageFlagBits::CpuModified)) {
        image.flags |= ImageFlagBits::CpuModified;
        ++bank_generation;
        image.dirty_layers.assign(Common::DivCeil(layers, 64U), 0);
    }
    const u64 begin = (std::max<u64>)(cpu_addr, image.cpu_addr) - image.cpu_addr;
    const u64 end =
        (std::min<u64>)(u64{cpu_addr} + size, image.cpu_addr + image.guest_size_bytes) -
        image.cpu_addr;
    const u64 stride = image.info.layer_stride;
    if (end <= begin || stride == 0) {
        return;
    }
    const u32 last = (std::min)(static_cast<u32>((end - 1) / stride), layers - 1);
    for (u32 layer = static_cast<u32>(begin / stride); layer <= last; ++layer) {
        image.dirty_layers[layer / 64] |= u64{1} << (layer % 64);
    }
}

template <class P>
void TextureCache<P>::UploadLayers(Image& image, std::span<const u32> layers, bool accelerated) {
    constexpr u64 ChunkBytes = 32_MiB;
    const u32 first_level = image.host_level_offset;
    const size_t mip_offset =
        first_level != 0 ? FullUploadSwizzles(image.info)[first_level].buffer_offset : 0;
    const size_t upload_stride = image.info.layer_stride - mip_offset;
    const bool is_sparse = image.info.is_sparse || True(image.flags & ImageFlagBits::Sparse);
    image.last_upload_hash.reset();
    if (image.layer_upload_hashes.size() != static_cast<size_t>(image.info.resources.layers)) {
        image.layer_upload_hashes.assign(static_cast<size_t>(image.info.resources.layers),
                                         std::nullopt);
    }

    auto note_skip = [&](u64 skipped_bytes) {
        ++identical_upload_skips;
        identical_upload_skipped_bytes += skipped_bytes;
        static Common::LogBudget skip_log_budget;
        if (const auto note = skip_log_budget.Next(); note.log) {
            LOG_INFO(HW_GPU,
                     "Skipped identical/unmapped layer upload at {:#x} ({}x{}x{}, {} KiB); "
                     "total skips={} ({} MiB)",
                     image.gpu_addr, image.info.size.width, image.info.size.height,
                     image.info.resources.layers, skipped_bytes >> 10, identical_upload_skips,
                     identical_upload_skipped_bytes >> 20);
        }
    };

    if (accelerated) {
        if constexpr (requires { &Runtime::AccelerateImageUploadLayers; }) {
            const size_t chunk_layers = static_cast<size_t>(
                (std::max<u64>)(1, ChunkBytes / (std::max<u64>)(upload_stride, 1)));
            auto uploads = FullUploadSwizzles(image.info);
            if (first_level != 0) {
                uploads.erase(uploads.begin(), uploads.begin() + first_level);
                for (auto& upload : uploads) {
                    upload.buffer_offset -= mip_offset;
                }
            }
            for (size_t first = 0; first < layers.size(); first += chunk_layers) {
                const auto chunk =
                    layers.subspan(first, (std::min)(chunk_layers, layers.size() - first));
                const size_t chunk_bytes = upload_stride * chunk.size();
                std::optional<DeferredUploadStaging<Runtime>> deferred_staging;
                std::optional<decltype(runtime.UploadStagingBuffer(chunk_bytes))> direct_staging;
                auto ensure_staging = [&]() -> auto& {
                    if constexpr (P::DEFERRED_UPLOAD_STAGING) {
                        if (!deferred_staging) {
                            deferred_staging.emplace(runtime, chunk_bytes);
                        }
                        return deferred_staging->Get();
                    } else {
                        if (!direct_staging) {
                            direct_staging.emplace(runtime.UploadStagingBuffer(chunk_bytes));
                        }
                        return *direct_staging;
                    }
                };
                std::vector<u32> active_layers;
                std::vector<std::pair<u32, ImageBase::UploadContentHash>> committed_hashes;
                active_layers.reserve(chunk.size());
                committed_hashes.reserve(chunk.size());
                for (const u32 layer : chunk) {
                    const GPUVAddr layer_addr =
                        image.gpu_addr + u64{layer} * image.info.layer_stride + mip_offset;
                    const bool unmapped =
                        is_sparse &&
                        gpu_memory->GetSubmappedRange(layer_addr, upload_stride).empty();
                    if (unmapped) {
                        if (image.layer_upload_hashes[layer] &&
                            image.layer_upload_hashes[layer]->unmapped_zero) {
                            note_skip(upload_stride);
                            continue;
                        }
                        image.layer_upload_hashes[layer].reset();
                        auto& staging = ensure_staging();
                        std::memset(staging.mapped_span.data() +
                                        active_layers.size() * upload_stride,
                                    0, upload_stride);
                        active_layers.push_back(layer);
                        committed_hashes.emplace_back(layer,
                                                      ImageBase::UploadContentHash{{}, true});
                        continue;
                    }
                    swizzle_data_buffer.resize_destructive(upload_stride);
                    gpu_memory->ReadBlock(layer_addr, swizzle_data_buffer.data(), upload_stride,
                                          VideoCommon::CacheType::NoTextureCache);
                    const u128 hash = Common::CityHash128(
                        reinterpret_cast<const char*>(swizzle_data_buffer.data()), upload_stride);
                    if (image.layer_upload_hashes[layer] &&
                        !image.layer_upload_hashes[layer]->unmapped_zero &&
                        image.layer_upload_hashes[layer]->hash == hash) {
                        note_skip(upload_stride);
                        continue;
                    }
                    image.layer_upload_hashes[layer].reset();
                    auto& staging = ensure_staging();
                    std::memcpy(staging.mapped_span.data() + active_layers.size() * upload_stride,
                                swizzle_data_buffer.data(), upload_stride);
                    active_layers.push_back(layer);
                    committed_hashes.emplace_back(layer,
                                                  ImageBase::UploadContentHash{hash, false});
                }
                if (!active_layers.empty()) {
                    runtime.AccelerateImageUploadLayers(image, ensure_staging(), uploads,
                                                        active_layers);
                    for (const auto& [layer, h] : committed_hashes) {
                        image.layer_upload_hashes[layer] = h;
                    }
                }
            }
        }
        return;
    }

    ImageInfo layer_info = image.info;
    layer_info.resources.layers = 1;
    ImageInfo host_layer_info = layer_info;
    if (first_level != 0) {
        host_layer_info.size.width = (std::max)(host_layer_info.size.width >> first_level, 1U);
        host_layer_info.size.height = (std::max)(host_layer_info.size.height >> first_level, 1U);
        host_layer_info.resources.levels -= static_cast<s32>(first_level);
    }
    const size_t layer_size = CalculateUnswizzledSizeBytes(host_layer_info);
    const size_t chunk_layers = static_cast<size_t>(
        (std::max<u64>)(1, ChunkBytes / (std::max<u64>)(layer_size, 1)));
    for (size_t first = 0; first < layers.size(); first += chunk_layers) {
        const auto chunk = layers.subspan(first, (std::min)(chunk_layers, layers.size() - first));
        const size_t chunk_bytes = layer_size * chunk.size();
        std::optional<DeferredUploadStaging<Runtime>> deferred_staging;
        std::optional<decltype(runtime.UploadStagingBuffer(chunk_bytes))> direct_staging;
        auto ensure_staging = [&]() -> auto& {
            if constexpr (P::DEFERRED_UPLOAD_STAGING) {
                if (!deferred_staging) {
                    deferred_staging.emplace(runtime, chunk_bytes);
                }
                return deferred_staging->Get();
            } else {
                if (!direct_staging) {
                    direct_staging.emplace(runtime.UploadStagingBuffer(chunk_bytes));
                }
                return *direct_staging;
            }
        };
        std::vector<BufferImageCopy> copies;
        std::vector<std::pair<u32, ImageBase::UploadContentHash>> committed_hashes;
        copies.reserve(chunk.size() * static_cast<size_t>(host_layer_info.resources.levels));
        committed_hashes.reserve(chunk.size());
        size_t out_slot = 0;
        for (const u32 layer : chunk) {
            const GPUVAddr layer_addr =
                image.gpu_addr + u64{layer} * image.info.layer_stride + mip_offset;
            const bool unmapped =
                is_sparse && gpu_memory->GetSubmappedRange(layer_addr, upload_stride).empty();
            if (unmapped) {
                if (image.layer_upload_hashes[layer] &&
                    image.layer_upload_hashes[layer]->unmapped_zero) {
                    note_skip(upload_stride);
                    continue;
                }
                image.layer_upload_hashes[layer].reset();
                auto& staging = ensure_staging();
                auto dst_span = staging.mapped_span.subspan(out_slot * layer_size, layer_size);
                std::memset(dst_span.data(), 0, dst_span.size_bytes());
                auto layer_copies = MakeHostLayerUploadCopies(layer_info, first_level);
                for (BufferImageCopy& copy : layer_copies) {
                    copy.buffer_offset += out_slot * layer_size;
                    copy.image_subresource.base_layer = static_cast<s32>(layer);
                    copies.push_back(copy);
                }
                committed_hashes.emplace_back(layer, ImageBase::UploadContentHash{{}, true});
                ++out_slot;
                continue;
            }
            Tegra::Memory::GpuGuestMemory<u8, Tegra::Memory::GuestMemoryFlags::UnsafeRead>
                swizzle_data(*gpu_memory, layer_addr, upload_stride, &swizzle_data_buffer);
            const u128 hash = Common::CityHash128(
                reinterpret_cast<const char*>(swizzle_data.data()), swizzle_data.size());
            if (image.layer_upload_hashes[layer] &&
                !image.layer_upload_hashes[layer]->unmapped_zero &&
                image.layer_upload_hashes[layer]->hash == hash) {
                note_skip(upload_stride);
                continue;
            }
            image.layer_upload_hashes[layer].reset();
            auto& staging = ensure_staging();
            auto layer_copies = UnswizzleImage(
                *gpu_memory, layer_addr, layer_info, swizzle_data,
                staging.mapped_span.subspan(out_slot * layer_size, layer_size), first_level);
            for (BufferImageCopy& copy : layer_copies) {
                copy.buffer_offset += out_slot * layer_size;
                copy.image_subresource.base_layer = static_cast<s32>(layer);
                copies.push_back(copy);
            }
            committed_hashes.emplace_back(layer, ImageBase::UploadContentHash{hash, false});
            ++out_slot;
        }
        if (!copies.empty()) {
            image.UploadMemory(ensure_staging(), copies);
            for (const auto& [layer, h] : committed_hashes) {
                image.layer_upload_hashes[layer] = h;
            }
        }
    }
}

template <class P>
template <typename StagingBuffer>
void TextureCache<P>::UploadImageContents(Image& image, StagingBuffer& staging, bool accelerated) {
    image.last_upload_hash.reset();
    image.layer_upload_hashes.clear();
    const std::span<u8> mapped_span = staging.mapped_span;
    const GPUVAddr gpu_addr = image.gpu_addr;
    // Statistics (P8, metric 13): the steps of this upload, stamped only here, on the path that does the work.
    ResolveStats::UploadTimer timer;

    if (accelerated) {
        if (image.host_level_offset != 0) {
            // Only mip levels >= host_level_offset exist on the host: read each layer's mip tail
            // into the compact staging buffer and decode those levels (ported from lichii).
            auto uploads = FullUploadSwizzles(image.info);
            const size_t level_offset = uploads[image.host_level_offset].buffer_offset;
            const size_t tail = image.info.layer_stride - level_offset;
            for (s32 layer = 0; layer < image.info.resources.layers; ++layer) {
                gpu_memory->ReadBlock(gpu_addr + u64(layer) * image.info.layer_stride + level_offset,
                                      mapped_span.data() + size_t(layer) * tail, tail,
                                      VideoCommon::CacheType::NoTextureCache);
            }
            timer.Mark(ResolveStats::StageRead);
            uploads.erase(uploads.begin(), uploads.begin() + image.host_level_offset);
            for (auto& upload : uploads) {
                upload.buffer_offset -= level_offset;
            }
            runtime.AccelerateImageUpload(image, staging, uploads, 0, 0);
            timer.Mark(ResolveStats::StageCommand);
            NoteUploadCostForStats(image, timer);
            return;
        }
        gpu_memory->ReadBlock(gpu_addr, mapped_span.data(), mapped_span.size_bytes(),
                              VideoCommon::CacheType::NoTextureCache);
        timer.Mark(ResolveStats::StageRead);
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) {
            // Statistics (P8): counted, not hashed. The bytes are only in `mapped_span`, the mapped staging buffer of
            // the host (write-combined memory, very slow to read back): no statistic may read it. Hashing it took the
            // FE from 19 to 7 FPS (gpu-contract-inventory.md 7.10.1).
            BackStats::Add(BackStats::shared.image_upload_unhashed_n, 1);
            BackStats::Add(BackStats::shared.image_upload_unhashed_bytes, mapped_span.size_bytes());
            ++ResolveStats::call.uploads;
            ResolveStats::call.upload_bytes += mapped_span.size_bytes();
        }
        const auto uploads = FullUploadSwizzles(image.info);
        runtime.AccelerateImageUpload(image, staging, uploads, 0, 0);
        timer.Mark(ResolveStats::StageCommand);
        NoteUploadCostForStats(image, timer);
        return;
    }

    Tegra::Memory::GpuGuestMemory<u8, Tegra::Memory::GuestMemoryFlags::UnsafeRead> swizzle_data(
        *gpu_memory, gpu_addr, image.guest_size_bytes, &swizzle_data_buffer);
    timer.Mark(ResolveStats::StageRead);
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) { // the hash of the full P8 line (3.38)
        NoteUploadForStats(image, std::span<const u8>(swizzle_data.data(), swizzle_data.size()));
    }
    timer.Mark(ResolveStats::StageHash);
    if (True(image.flags & ImageFlagBits::Converted)) {
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Upload, VideoCommon::BackStatsSelection::Level::Full) && IsPixelFormatASTC(image.info.format)) {
            BackStats::Add(BackStats::shared.astc_cpu_conversions, 1);
        }
        unswizzle_data_buffer.resize_destructive(image.unswizzled_size_bytes);
        auto copies = UnswizzleImage(*gpu_memory, gpu_addr, image.info, swizzle_data, unswizzle_data_buffer);
        timer.Mark(ResolveStats::StageUnswizzle);
        ConvertImage(unswizzle_data_buffer, image.info, mapped_span, copies);
        timer.Mark(ResolveStats::StageConvert);
        image.UploadMemory(staging, copies);
    } else {
        const auto copies = UnswizzleImage(*gpu_memory, gpu_addr, image.info, swizzle_data, mapped_span);
        timer.Mark(ResolveStats::StageUnswizzle);
        image.UploadMemory(staging, copies);
    }
    timer.Mark(ResolveStats::StageCommand);
    NoteUploadCostForStats(image, timer);
}

template <class P>
ResolveStats::ImageShape TextureCache<P>::ShapeForStats(const ImageBase& image) {
    const ImageInfo& info = image.info;
    return {static_cast<u32>(info.format), static_cast<u32>(info.type), info.size.width, info.size.height,
            info.size.depth, static_cast<u32>(info.resources.levels), static_cast<u32>(info.resources.layers),
            info.num_samples};
}

template <class P>
void TextureCache<P>::NoteUploadForStats(const ImageBase& image, std::span<const u8> guest_bytes) {
    // Statistics only (perf-ledger.md 4, P8), called with them on: one hash of the bytes the upload has just read,
    // compared with the hash of the image's last upload. `guest_bytes` must be ordinary memory, never a mapped buffer of
    // the host (see the accelerated branch of UploadImageContents). Bytes equal to the last upload are work thrown away (an image
    // marked as modified by a write that did not change it).
    namespace BackStats = VideoCommon::BackStats;
    auto& shared = BackStats::shared;
    const u64 bytes = guest_bytes.size();
    const u64 hash = Common::CityHash64(reinterpret_cast<const char*>(guest_bytes.data()), guest_bytes.size());
    const u64 interval = shared.image_upload_interval.load(std::memory_order_relaxed);
    const auto result = upload_stats.Note(image.gpu_addr, bytes, static_cast<u32>(image.info.format), hash, interval);
    ++ResolveStats::call.uploads;
    ResolveStats::call.upload_bytes += bytes;
    if (result.kind == ResolveStats::UploadTable::Kind::First) {
        BackStats::Add(shared.image_upload_first_n, 1);
        BackStats::Add(shared.image_upload_first_bytes, bytes);
        return;
    }
    BackStats::Add(shared.image_upload_resent_n, 1);
    BackStats::Add(shared.image_upload_resent_bytes, bytes);
    if (result.kind == ResolveStats::UploadTable::Kind::Same) {
        BackStats::Add(shared.image_upload_same_n, 1);
        BackStats::Add(shared.image_upload_same_bytes, bytes);
    }
    if (result.resent_in_interval == 1) {
        BackStats::Add(shared.image_upload_distinct, 1);
    }
    // The image resent most often in this interval (writers hold the cache lock; the report reads without it).
    const bool same_interval = shared.image_upload_top_interval.load(std::memory_order_relaxed) == interval;
    if (!same_interval || result.resent_in_interval > shared.image_upload_top_n.load(std::memory_order_relaxed)) {
        shared.image_upload_top_interval.store(interval, std::memory_order_relaxed);
        shared.image_upload_top_n.store(result.resent_in_interval, std::memory_order_relaxed);
        shared.image_upload_top_address.store(image.gpu_addr, std::memory_order_relaxed);
        shared.image_upload_top_bytes.store(bytes, std::memory_order_relaxed);
        shared.image_upload_top_path.store(created_stats.Find(image.gpu_addr), std::memory_order_relaxed);
        shared.image_upload_top_format.store(static_cast<u64>(image.info.format), std::memory_order_relaxed);
        shared.image_upload_top_extent.store(u64{image.info.size.width} | (u64{image.info.size.height} << 32),
                                             std::memory_order_relaxed);
    }
}

template <class P>
void TextureCache<P>::NoteUploadCostForStats(const ImageBase& image, const ResolveStats::UploadTimer& timer) {
    // Statistics only (P8, metric 13), under the cache lock like the rest of the upload: the steps of this upload go
    // to the interval's totals, and it takes a place among the three dearest of the interval if it is dearer than one.
    if (!timer.On()) {
        return;
    }
    namespace BackStats = VideoCommon::BackStats;
    auto& shared = BackStats::shared;
    for (size_t stage = 0; stage < timer.ticks.size(); ++stage) {
        BackStats::Add(shared.upload_stage_ticks[stage], timer.ticks[stage]);
    }
    BackStats::Add(shared.upload_timed_n, 1);
    const u64 interval = shared.image_upload_interval.load(std::memory_order_relaxed);
    if (shared.upload_cost_interval.load(std::memory_order_relaxed) != interval) {
        for (auto& ticks : shared.upload_cost_ticks) {
            ticks.store(0, std::memory_order_relaxed);
        }
        shared.upload_cost_interval.store(interval, std::memory_order_relaxed);
    }
    const u64 cost = timer.Cost();
    size_t cheapest = 0;
    for (size_t slot = 1; slot < shared.upload_cost_ticks.size(); ++slot) {
        if (shared.upload_cost_ticks[slot].load(std::memory_order_relaxed) <
            shared.upload_cost_ticks[cheapest].load(std::memory_order_relaxed)) {
            cheapest = slot;
        }
    }
    if (cost <= shared.upload_cost_ticks[cheapest].load(std::memory_order_relaxed)) {
        return;
    }
    shared.upload_cost_ticks[cheapest].store(cost, std::memory_order_relaxed);
    shared.upload_cost_bytes[cheapest].store(image.guest_size_bytes, std::memory_order_relaxed);
    shared.upload_cost_format[cheapest].store(static_cast<u64>(image.info.format), std::memory_order_relaxed);
    shared.upload_cost_extent[cheapest].store(u64{image.info.size.width} | (u64{image.info.size.height} << 32),
                                              std::memory_order_relaxed);
}

template <class P>
ImageViewId TextureCache<P>::CreateImageView(const TICEntry& raw_config) {
    // The same reading as a posted dispatch's written images (ResolveTextureEntry, docs/critical-path-study.md 10.171).
    const TextureEntryImage resolved = ResolveTextureEntry(raw_config, gpu_memory->UsesNativeTiling());
    const TICEntry& config = resolved.config;
    const ImageInfo& info = resolved.info;
    if (info.type == ImageType::Buffer) {
        const ImageViewInfo view_info(config, 0);
        return slot_image_views.insert(runtime, info, view_info, resolved.image_address);
    }
    const GPUVAddr image_gpu_addr = resolved.image_address;
    ImageId image_id;
    {
        const ResolveStats::CreatePathScope path{create_path_stats, ResolveStats::CreatedSampled};
        image_id = FindOrInsertImage(info, image_gpu_addr);
    }
    if (!image_id) {
        // R5 (S16.16 M-6): the entry was valid but no image could be found or inserted for it.
        const u64 total = VideoCommon::NoteHealth(VideoCommon::HealthSign::ViewNullNoImage);
        static Common::LogBudget budget;
        if (budget.Next().log) {
            LOG_WARNING(HW_GPU, "texture entry without an image: the null view is bound (gpu_addr={:#x}, total {})",
                        image_gpu_addr, total);
        }
        return NULL_IMAGE_VIEW_ID;
    }
    ImageBase& image = slot_images[image_id];
    const std::optional<SubresourceBase> found_base = image.TryFindBase(config.Address());
    if (!found_base) {
        // The image found for the entry has no subresource at its address: .value() threw here
        // (xLichx bce7acdb). The null view is bound, counted.
        static Common::LogBudget budget;
        const Common::LogBudget::Note note = budget.Next();
        if (note.log) {
            LOG_WARNING(HW_GPU, "texture entry with no subresource of its image: the null view is bound (image {:#x}, entry {:#x}, total {})",
                        image.gpu_addr, config.Address(), note.total);
        }
        return NULL_IMAGE_VIEW_ID;
    }
    const SubresourceBase base = *found_base;
    ASSERT(base.level == 0);
    const ImageViewInfo view_info(config, base.layer);
    const ImageViewId image_view_id = FindOrEmplaceImageView(image_id, view_info);
    ImageViewBase& image_view = slot_image_views[image_view_id];
    image_view.flags |= ImageViewFlagBits::Strong;
    image.flags |= ImageFlagBits::Strong;
    return image_view_id;
}

template <class P>
ImageId TextureCache<P>::FindOrInsertImage(const ImageInfo& info, GPUVAddr gpu_addr,
                                           RelaxedOptions options,
                                           const RenderTargetRequest* target) {
    if (const ImageId image_id = FindImage(info, gpu_addr, options); image_id) {
        return image_id;
    }
    return InsertImage(info, gpu_addr, options, target);
}

template <class P>
ImageId TextureCache<P>::FindImage(const ImageInfo& info, GPUVAddr gpu_addr,
                                   RelaxedOptions options) {
    const std::optional<DAddr> cpu_addr =
        ImageCpuAddress(gpu_addr, CalculateGuestSizeInBytes(info));
    if (!cpu_addr) {
        return ImageId{};
    }
    const bool broken_views =
        runtime.HasBrokenTextureViewFormats() || True(options & RelaxedOptions::ForceBrokenViews);
    const bool native_bgr = runtime.HasNativeBgr();
    const bool flexible_formats = True(options & RelaxedOptions::Format);
    ImageId image_id{};
    boost::container::small_vector<ImageId, 8> image_ids;
    const auto lambda = [&](ImageId existing_image_id, ImageBase& existing_image) {
        if (True(existing_image.flags & ImageFlagBits::Remapped)) {
            return false;
        }
        if (info.type == ImageType::Linear || existing_image.info.type == ImageType::Linear)
            [[unlikely]] {
            const bool strict_size = False(options & RelaxedOptions::Size) &&
                                     True(existing_image.flags & ImageFlagBits::Strong);
            const ImageInfo& existing = existing_image.info;
            if (existing_image.gpu_addr == gpu_addr && existing.type == info.type &&
                existing.pitch == info.pitch &&
                IsPitchLinearSameSize(existing, info, strict_size) &&
                IsViewCompatible(existing.format, info.format, broken_views, native_bgr)) {
                image_id = existing_image_id;
                image_ids.push_back(existing_image_id);
                return !flexible_formats && existing.format == info.format;
            }
        } else if (IsSubresource(info, existing_image, gpu_addr, options, broken_views,
                                 native_bgr)) {
            image_id = existing_image_id;
            image_ids.push_back(existing_image_id);
            return !flexible_formats && existing_image.info.format == info.format;
        }
        return false;
    };
    const u64 size_bytes = CalculateGuestSizeInBytes(info);
    if (channel_state->sparse_page_table != nullptr && !channel_state->sparse_page_table->empty()) {
        ForEachSparseImageInRegion(channel_state->gpu_memory.GetID(), gpu_addr, size_bytes, lambda);
    }
    const bool use_sparse_table_only =
        *cpu_addr < ~(1ULL << 40) && size_bytes >= 16_MiB &&
        !gpu_memory->IsContinuousRange(gpu_addr, size_bytes);
    if ((!image_id || flexible_formats) && !use_sparse_table_only) {
        ForEachImageInRegion(*cpu_addr, size_bytes, lambda);
    }
    if (image_ids.size() <= 1) [[likely]] {
        return image_id;
    }
    auto image_ids_compare = [this](ImageId a, ImageId b) {
        auto& image_a = slot_images[a];
        auto& image_b = slot_images[b];
        return image_a.modification_tick < image_b.modification_tick;
    };
    return *std::ranges::max_element(image_ids, image_ids_compare);
}

template <class P>
bool TextureCache<P>::ImageCanRescale(ImageBase& image) {
    if (!image.info.rescaleable) {
        return false;
    }
    if (Settings::values.resolution_info.downscale && !image.info.downscaleable) {
        return false;
    }
    if (True(image.flags & (ImageFlagBits::Rescaled | ImageFlagBits::CheckingRescalable))) {
        return true;
    }
    if (True(image.flags & ImageFlagBits::IsRescalable)) {
        return true;
    }
    image.flags |= ImageFlagBits::CheckingRescalable;
    for (const auto& alias : image.aliased_images) {
        Image& other_image = slot_images[alias.id];
        if (!ImageCanRescale(other_image)) {
            image.flags &= ~ImageFlagBits::CheckingRescalable;
            return false;
        }
    }
    image.flags &= ~ImageFlagBits::CheckingRescalable;
    image.flags |= ImageFlagBits::IsRescalable;
    return true;
}

template <class P>
void TextureCache<P>::InvalidateScale(Image& image) {
    if (image.scale_tick <= frame_tick) {
        image.scale_tick = frame_tick + 1;
    }
    const std::span<const ImageViewId> image_view_ids = image.image_view_ids;
    auto& dirty = maxwell3d->dirty.flags;
    DrawSplit::WriteFlag(dirty, Dirty::RenderTargets, true, DrawSides::Site::DirtyRescale);
    DrawSplit::WriteFlag(dirty, Dirty::ZetaBuffer, true, DrawSides::Site::DirtyRescale);
    for (size_t rt = 0; rt < NUM_RT; ++rt) {
        DrawSplit::WriteFlag(dirty, Dirty::ColorBuffer0 + rt, true, DrawSides::Site::DirtyRescale);
    }
    for (const ImageViewId image_view_id : image_view_ids) {
        std::ranges::replace(render_targets.color_buffer_ids, image_view_id, ImageViewId{});
        if (render_targets.depth_buffer_id == image_view_id) {
            render_targets.depth_buffer_id = ImageViewId{};
        }
    }
    RemoveImageViewReferences(image_view_ids);
    RemoveFramebuffers(image_view_ids);
    for (const ImageViewId image_view_id : image_view_ids) {
        OnBindlessImageViewDeleted(image_view_id);
        sentenced_image_view.Push(std::move(slot_image_views[image_view_id]));
        slot_image_views.erase(image_view_id);
    }
    image.image_view_ids.clear();
    image.image_view_infos.clear();
    for (size_t c : active_channel_ids) {
        auto& channel_info = channel_storage[c];
#ifndef NDEBUG
        // A walk over every entry of every channel for each image: debug builds only (V2.1 of
        // docs/speed-round.md; Frizti/Fritchii dbd9572a, Eglantine). The tables are invalidated
        // below, so every entry is written again before VisitImageView reads it.
        if constexpr (ENABLE_VALIDATION) {
            std::ranges::fill(channel_info.graphics_image_view_ids, CORRUPT_ID);
            std::ranges::fill(channel_info.compute_image_view_ids, CORRUPT_ID);
        }
#endif
        channel_info.graphics_image_table.Invalidate();
        channel_info.compute_image_table.Invalidate();
    }
    has_deleted_images = true;
    ++bank_generation; // Views erased: their ids may be reused
    ++view_generation;
}

template <class P>
u64 TextureCache<P>::GetScaledImageSizeBytes(const ImageBase& image) {
    const u64 scale_up = static_cast<u64>(Settings::values.resolution_info.up_scale *
                                          Settings::values.resolution_info.up_scale);
    const u64 down_shift = static_cast<u64>(Settings::values.resolution_info.down_shift +
                                            Settings::values.resolution_info.down_shift);
    const u64 image_size_bytes =
        static_cast<u64>((std::max)(image.guest_size_bytes, image.unswizzled_size_bytes));
    const u64 tentative_size = (image_size_bytes * scale_up) >> down_shift;
    const u64 fitted_size = Common::AlignUp(tentative_size, 1024);
    return fitted_size;
}

template <class P>
void TextureCache<P>::QueueAsyncDecode(Image& image, ImageId image_id) {
    image.last_upload_hash.reset();
    image.layer_upload_hashes.clear();
    UNIMPLEMENTED_IF(False(image.flags & ImageFlagBits::Converted));
    LOG_INFO(HW_GPU, "Queuing async texture decode");

    image.flags |= ImageFlagBits::IsDecoding;
    auto decode = std::make_unique<AsyncDecodeContext>();
    auto* decode_ptr = decode.get();
    decode->image_id = image_id;
    async_decodes.push_back(std::move(decode));

    std::vector<u8> local_unswizzle_data_buffer(image.unswizzled_size_bytes, 0);
    Tegra::Memory::GpuGuestMemory<u8, Tegra::Memory::GuestMemoryFlags::UnsafeRead> swizzle_data(*gpu_memory, image.gpu_addr, image.guest_size_bytes, &swizzle_data_buffer);
    auto copies = UnswizzleImage(*gpu_memory, image.gpu_addr, image.info, swizzle_data, local_unswizzle_data_buffer);
    const size_t out_size = MapSizeBytes(image);

    auto func = [out_size, copies, info = image.info,
                 input = std::move(local_unswizzle_data_buffer),
                 async_decode = decode_ptr]() mutable {
        async_decode->decoded_data.resize_destructive(out_size);
        std::span copies_span{copies.data(), copies.size()};
        ConvertImage(input, info, async_decode->decoded_data, copies_span);

        // TODO: Do we need this lock?
        std::unique_lock lock{async_decode->mutex};
        async_decode->copies = std::move(copies);
        async_decode->complete = true;
    };
    texture_decode_worker.QueueWork(std::move(func));
}

template <class P>
void TextureCache<P>::QueueAsyncUnswizzle(Image& image, ImageId image_id) {
    image.last_upload_hash.reset();
    image.layer_upload_hashes.clear();
    if (True(image.flags & ImageFlagBits::IsDecoding)) {
        return;
    }

    image.flags |= ImageFlagBits::IsDecoding;

    unswizzle_queue.push_back({
        .image_id = image_id,
        .info = image.info
    });
}

template <class P>
void TextureCache<P>::TickAsyncDecode() {
    bool has_uploads{};
    auto i = async_decodes.begin();
    while (i != async_decodes.end()) {
        auto* async_decode = i->get();
        std::unique_lock lock{async_decode->mutex};
        if (!async_decode->complete) {
            ++i;
            continue;
        }
        if (async_decode->cancelled) {
            lock.unlock();
            i = async_decodes.erase(i);
            continue;
        }
        Image& image = slot_images[async_decode->image_id];
        if (async_decode->decoded_data.size() > MapSizeBytes(image)) {
            LOG_ERROR(HW_GPU, "Async decode of {} bytes for a {}-byte image at {:#x}, dropped",
                      async_decode->decoded_data.size(), MapSizeBytes(image), image.gpu_addr);
            image.flags &= ~ImageFlagBits::IsDecoding;
            lock.unlock();
            i = async_decodes.erase(i);
            continue;
        }
        auto staging = runtime.UploadStagingBuffer(MapSizeBytes(image));
        std::memcpy(staging.mapped_span.data(), async_decode->decoded_data.data(),
                    async_decode->decoded_data.size());
        image.UploadMemory(staging, async_decode->copies);
        image.flags &= ~ImageFlagBits::IsDecoding;
        has_uploads = true;
        lock.unlock();
        i = async_decodes.erase(i);
    }
    if (has_uploads) {
        runtime.InsertUploadMemoryBarrier();
    }
}

template <class P>
void TextureCache<P>::TickAsyncUnswizzle() {
    if (unswizzle_queue.empty()) {
        return;
    }

    if(current_unswizzle_frame > 0) {
        current_unswizzle_frame--;
        return;
    }

    PendingUnswizzle& task = unswizzle_queue.front();
    Image& image = slot_images[task.image_id];

    if (!task.initialized) {
        task.total_size = MapSizeBytes(image);
        task.staging_buffer = runtime.UploadStagingBuffer(task.total_size, true);

        const auto& info = image.info;
        const u32 bytes_per_block = BytesPerBlock(info.format);
        const u32 width_blocks = Common::DivCeil(info.size.width, 4u);
        const u32 height_blocks = Common::DivCeil(info.size.height, 4u);

        const u32 stride = width_blocks * bytes_per_block;
        const u32 aligned_height = height_blocks;
        task.bytes_per_slice = static_cast<size_t>(stride) * aligned_height;
        task.last_submitted_offset = 0;
        task.initialized = true;
    }

    // Read data
    if (task.current_offset < task.total_size) {
        const size_t remaining = task.total_size - task.current_offset;

        size_t copy_amount = (std::min)(swizzle_chunk_size, remaining);

        if (remaining > swizzle_chunk_size) {
            copy_amount = (copy_amount / task.bytes_per_slice) * task.bytes_per_slice;
            if (copy_amount == 0) copy_amount = task.bytes_per_slice;
        }

        gpu_memory->ReadBlock(image.gpu_addr + task.current_offset,
                              task.staging_buffer.mapped_span.data() + task.current_offset,
                              copy_amount);
        task.current_offset += copy_amount;
    }

    const bool is_final_batch = task.current_offset >= task.total_size;
    const size_t bytes_ready = task.current_offset - task.last_submitted_offset;
    const u32 complete_slices = static_cast<u32>(bytes_ready / task.bytes_per_slice);

    if (complete_slices >= swizzle_slices_per_batch || (is_final_batch && complete_slices > 0)) {
        const u32 z_start = static_cast<u32>(task.last_submitted_offset / task.bytes_per_slice);
        const u32 slices_to_process = (std::min)(complete_slices, swizzle_slices_per_batch);
        const u32 z_count = (std::min)(slices_to_process, image.info.size.depth - z_start);

        if (z_count > 0) {
            const auto uploads = FullUploadSwizzles(task.info);
            runtime.AccelerateImageUpload(image, task.staging_buffer, uploads, z_start, z_count);
            task.last_submitted_offset += (static_cast<size_t>(z_count) * task.bytes_per_slice);
        }
    }

    // Check if complete
    const u32 slices_submitted = static_cast<u32>(task.last_submitted_offset / task.bytes_per_slice);
    const bool all_slices_submitted = slices_submitted >= image.info.size.depth;

    if (is_final_batch && all_slices_submitted) {
        runtime.FreeDeferredStagingBuffer(task.staging_buffer);
        image.flags &= ~ImageFlagBits::IsDecoding;
        unswizzle_queue.pop_front();

        // Wait 4 frames to process the next entry
        current_unswizzle_frame = 4u;
    }
}

template <class P>
bool TextureCache<P>::ScaleUp(Image& image) {
    image.last_upload_hash.reset();
    image.layer_upload_hashes.clear();
    const bool has_copy = image.HasScaled();
    const bool rescaled = image.ScaleUp();
    if (!has_copy && image.HasScaled()) {
        total_used_memory += GetScaledImageSizeBytes(image);
    }
    if (!rescaled) {
        return false;
    }
    InvalidateScale(image);
    return true;
}

template <class P>
bool TextureCache<P>::ScaleDown(Image& image) {
    image.last_upload_hash.reset();
    image.layer_upload_hashes.clear();
    const bool rescaled = image.ScaleDown();
    if (!rescaled) {
        return false;
    }
    InvalidateScale(image);
    return true;
}

template <class P>
std::optional<DAddr> TextureCache<P>::ImageCpuAddress(GPUVAddr gpu_addr, size_t size) const {
    if (const std::optional<DAddr> cpu_addr = gpu_memory->GpuToCpuAddress(gpu_addr)) {
        return cpu_addr;
    }
    if (const std::optional<DAddr> cpu_addr = gpu_memory->GpuToCpuAddress(gpu_addr, size)) {
        return cpu_addr;
    }
    // No CPU backing: a stand-in fixed by the GPU address, at or above ~(1 << 40) so TrackImage
    // skips it. A fresh address per insert meant the image was never found again and every use
    // created another one (Eglantine 2bd0285).
    constexpr GPUVAddr StandInRange = 1ULL << 40;
    if (gpu_addr >= StandInRange || size > StandInRange - gpu_addr - 1) {
        return std::nullopt;
    }
    return ~(1ULL << 40ULL) + gpu_addr;
}

template <class P>
ImageId TextureCache<P>::InsertImage(const ImageInfo& info, GPUVAddr gpu_addr,
                                     RelaxedOptions options, const RenderTargetRequest* target) {
    // Statistics (P8): the creation of an image and the resolution of its overlaps.
    const ResolveStats::Scope scope{ResolveStats::CreateImage};
    if (BackStats::Enabled()) {
        BackStats::Add(BackStats::shared.images_created, 1);
        ++ResolveStats::call.created;
    }
    const bool census_probe =
        BackStats::Probes(BackStatsSelection::Group::Textures, BackStatsSelection::Level::Medium);
    std::optional<DAddr> cpu_addr = ImageCpuAddress(gpu_addr, CalculateGuestSizeInBytes(info));
    if (!cpu_addr) {
        const DAddr fake_addr = ~(1ULL << 40ULL) + virtual_invalid_space;
        virtual_invalid_space += Common::AlignUp(CalculateGuestSizeInBytes(info), 32);
        cpu_addr = std::optional<DAddr>(fake_addr);
    }
    ASSERT_MSG(cpu_addr, "Tried to insert an image to an invalid gpu_addr={:#x}", gpu_addr);
    ImageInfo storage_info = info;
    storage_info.native_tiling = gpu_memory->UsesNativeTiling();
    const ImageId image_id = JoinImages(storage_info, gpu_addr, *cpu_addr, target);
    const Image& image = slot_images[image_id];
    if (census_probe) {
        // VM-0: the class it has when it is created (the flags the collector will read), in accounted bytes.
        BackStats::Add(BackStats::shared.video_memory_created_bytes[static_cast<size_t>(ClassOfImage(image))],
                       AccountedImageSize(image));
    }
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) {
        // Statistics (P8, metric 8): whether an image was deleted lately at the address of this one (the overlaps this
        // creation deleted included), and with which shape.
        const auto origin = deleted_stats.Classify(image.gpu_addr, ShapeForStats(image),
                                                   BackStats::shared.image_upload_interval.load(std::memory_order_relaxed));
        BackStats::Add(BackStats::shared.images_created_from[origin], 1);
        // Metric 13: the path that created it. A render target names its own by the same test as metric 9 (a clear in
        // progress or not); the others were named by their caller.
        created_stats.Note(image.gpu_addr, target ? (target->clear ? ResolveStats::CreatedRenderClear
                                                                   : ResolveStats::CreatedRenderDraw)
                                                  : create_path_stats);
    }
    // Using "image.gpu_addr" instead of "gpu_addr" is important because it might be different
    const auto [it, is_new] = image_allocs_table.try_emplace(image.gpu_addr);
    if (is_new) {
        it->second = slot_image_allocs.insert();
    }
    slot_image_allocs[it->second].images.push_back(image_id);
    return image_id;
}

template <class P>
ImageId TextureCache<P>::JoinImages(const ImageInfo& info, GPUVAddr gpu_addr, DAddr cpu_addr,
                                    const RenderTargetRequest* target) {
    ImageInfo new_info = info;
    const size_t size_bytes = CalculateGuestSizeInBytes(new_info);
    const bool broken_views = runtime.HasBrokenTextureViewFormats();
    const bool native_bgr = runtime.HasNativeBgr();
    join_overlap_ids.clear();
    join_overlaps_found.clear();
    join_left_aliased_ids.clear();
    join_right_aliased_ids.clear();
    join_ignore_textures.clear();
    join_bad_overlap_ids.clear();
    join_copies_to_do.clear();
    join_alias_indices.clear();
    const bool is_continuous = gpu_memory->IsContinuousRange(gpu_addr, size_bytes);
    // Keep unbacked stand-in ranges (cpu_addr >= ~(1 << 40), e.g. GPU-only bloom chains whose
    // stand-in address mirrors GPUVA 1:1) and small non-sparse surfaces on the regular CPU
    // overlap path so mip/subresource joins and aliases continue to work.
    const bool use_sparse_segments =
        !is_continuous && (new_info.is_sparse || cpu_addr < ~(1ULL << 40));
    const bool this_is_linear = info.type == ImageType::Linear;
    const auto region_check = [&](ImageId overlap_id, ImageBase& overlap) {
        if (join_overlaps_found.contains(overlap_id) ||
            join_ignore_textures.contains(overlap_id)) {
            return;
        }
        if (True(overlap.flags & ImageFlagBits::Remapped)) {
            join_ignore_textures.insert(overlap_id);
            return;
        }
        const bool overlap_is_linear = overlap.info.type == ImageType::Linear;
        if (this_is_linear != overlap_is_linear) {
            return;
        }
        if (this_is_linear && overlap_is_linear) {
            if (info.pitch == overlap.info.pitch && gpu_addr == overlap.gpu_addr) {
                // Alias linear images with the same pitch
                join_left_aliased_ids.push_back(overlap_id);
            }
            return;
        }
        join_overlaps_found.insert(overlap_id);
        constexpr bool strict_size = true;
        const std::optional<OverlapResult> solution = ResolveOverlap(
            new_info, gpu_addr, cpu_addr, overlap, strict_size, broken_views, native_bgr);
        if (solution) {
            gpu_addr = solution->gpu_addr;
            cpu_addr = solution->cpu_addr;
            new_info.resources = solution->resources;
            join_overlap_ids.push_back(overlap_id);
            join_copies_to_do.emplace_back(JoinCopy{false, overlap_id});
            return;
        }
        constexpr auto options = RelaxedOptions::Size | RelaxedOptions::Format;
        const ImageBase new_image_base(new_info, gpu_addr, cpu_addr);
        if (IsSubresource(new_info, overlap, gpu_addr, options, broken_views, native_bgr)) {
            join_left_aliased_ids.push_back(overlap_id);
            overlap.flags |= ImageFlagBits::Alias;
            join_copies_to_do.emplace_back(JoinCopy{true, overlap_id});
        } else if (IsSubresource(overlap.info, new_image_base, overlap.gpu_addr, options,
                                 broken_views, native_bgr)) {
            join_right_aliased_ids.push_back(overlap_id);
            overlap.flags |= ImageFlagBits::Alias;
            join_copies_to_do.emplace_back(JoinCopy{true, overlap_id});
        } else {
            join_bad_overlap_ids.push_back(overlap_id);
        }
    };
    if (!use_sparse_segments) {
        ForEachImageInRegion(cpu_addr, size_bytes, region_check);
    } else {
        for (const auto& [seg_gpu, seg_size] :
             gpu_memory->GetSubmappedRange(gpu_addr, size_bytes)) {
            if (const std::optional<DAddr> seg_cpu = gpu_memory->GpuToCpuAddress(seg_gpu)) {
                ForEachImageInRegion(*seg_cpu, seg_size, region_check);
            }
        }
    }
    const auto region_check_gpu = [&](ImageId overlap_id, ImageBase& overlap) {
        if (!join_overlaps_found.contains(overlap_id)) {
            if (True(overlap.flags & ImageFlagBits::Remapped)) {
                join_ignore_textures.insert(overlap_id);
            }
            if (overlap.gpu_addr == gpu_addr && overlap.guest_size_bytes == size_bytes) {
                join_ignore_textures.insert(overlap_id);
            }
        }
    };
    ForEachSparseImageInRegion(channel_state->gpu_memory.GetID(), gpu_addr, size_bytes,
                               region_check_gpu);

    bool can_rescale = info.rescaleable;
    bool any_rescaled = false;
    for (const auto& copy : join_copies_to_do) {
        if (!can_rescale) {
            break;
        }
        Image& sibling = slot_images[copy.id];
        can_rescale &= ImageCanRescale(sibling);
        any_rescaled |= True(sibling.flags & ImageFlagBits::Rescaled);
    }

    can_rescale &= any_rescaled;

    if (can_rescale) {
        for (const auto& copy : join_copies_to_do) {
            Image& sibling = slot_images[copy.id];
            ScaleUp(sibling);
        }
    } else {
        for (const auto& copy : join_copies_to_do) {
            Image& sibling = slot_images[copy.id];
            ScaleDown(sibling);
        }
    }

    // EXP43: a cleared render target that drifted off a same-shape predecessor relocates that
    // image in-place (keeping its VkImage, views, and framebuffers) instead of churning VRAM.
    const bool rt_churn = RtChurnEnabled();
    if (rt_churn && target != nullptr && target->clear != nullptr && !join_bad_overlap_ids.empty() &&
        join_copies_to_do.empty() && join_left_aliased_ids.empty() &&
        join_right_aliased_ids.empty() && join_ignore_textures.empty()) {
        if (const ImageId old_id = RelocationCandidate(new_info, gpu_addr, cpu_addr); old_id) {
            const ImageBase& candidate = slot_images[old_id];
            const u64 shape_key = RelocationShapeKey(new_info);
            const auto shape_it = relocation_guarded_shapes.find(shape_key);
            const bool guarded =
                (shape_it != relocation_guarded_shapes.end() && shape_it->second != 0) ||
                relocation_guarded_addresses.contains(gpu_addr) ||
                relocation_guarded_addresses.contains(candidate.gpu_addr);
            if (!guarded && IsCreatedByCoveringClear(target, candidate, false)) {
                RelocateImage(old_id, gpu_addr, cpu_addr);
                Image& moved = slot_images[old_id];
                for (const ImageId other_id : join_bad_overlap_ids) {
                    if (other_id == old_id) {
                        continue;
                    }
                    ImageBase& other = slot_images[other_id];
                    other.overlapping_images.push_back(old_id);
                    moved.overlapping_images.push_back(other_id);
                    if (other.info.resources.levels == 1 && other.info.block.depth == 0 &&
                        other.overlapping_images.size() > 1) {
                        other.flags |= ImageFlagBits::BadOverlap;
                    }
                    if (moved.info.resources.levels == 1 && moved.info.block.depth == 0 &&
                        moved.overlapping_images.size() > 1) {
                        moved.flags |= ImageFlagBits::BadOverlap;
                    }
                }
                ++rt_churn_relocated;
                return old_id;
            }
        }
        // EXP64: retire old same-address same-format depth predecessors untouched for >= 16 frames.
        if (target->is_depth_stencil) {
            RetireSlotPredecessors(new_info, gpu_addr);
        }
    }

    const ImageId new_image_id = slot_images.insert(runtime, new_info, gpu_addr, cpu_addr);
    Image& new_image = slot_images[new_image_id];

    new_image.allocation_tick = frame_tick;

    if (!gpu_memory->IsContinuousRange(new_image.gpu_addr, new_image.guest_size_bytes) &&
        (new_info.is_sparse || new_image.cpu_addr < ~(1ULL << 40))) {
        // Large backed non-contiguous GPU ranges (e.g. Switch 2 NativeRemap sparse pools whose
        // TIC descriptors omit Maxwell's legacy is_sparse bit) must register and track only their
        // actual mapped physical segments instead of a bogus multi-GB contiguous CPU span.
        // Unbacked stand-in images (cpu_addr >= ~(1 << 40)) keep their collision-free stand-in
        // span so GPU-only bloom/mip chains alias cleanly.
        new_image.flags |= ImageFlagBits::Sparse;
    }
    // docs/critical-path-study.md 10.140 (U3): the new image goes live before any overlap leaves, and each overlap
    // leaves with it as incoming (it is not in the table until RegisterImage below), so a page the two share is never
    // left with no image while the swap runs.
    LiveImage::Arrive(session_page_ledger, LiveImageTable{*this}, new_image_id, false, live_image_scratch,
                      live_incoming);

    for (const ImageId overlap_id : join_ignore_textures) {
        Image& overlap = slot_images[overlap_id];
        if (True(overlap.flags & ImageFlagBits::GpuModified)) {
            // An ignored overlap whose contents only exist on the GPU cannot be merged into the new image;
            // MKW's native sparse remaps hit this (texture_cache.h assert after NativeRemap, which aborted
            // the process). Drop the stale contents instead of aborting.
            LOG_WARNING(HW_GPU, "Dropping GPU-modified overlapping image at {:#x} while joining images",
                        overlap.gpu_addr);
        }
        if (True(overlap.flags & ImageFlagBits::Tracked)) {
            UntrackImage(overlap, overlap_id);
        }
        UnregisterImage(overlap_id, live_incoming);
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) {
            delete_path_stats = ResolveStats::DeleteOverlapIgnored;
        }
        DeleteImage(overlap_id);
    }

    // The aliases and the bad overlaps are registered before the upload decision (P-2a, docs/ocarina-walk-design.md
    // 41.2), so that it can read the copies AddImageAlias makes. Registration only touches metadata (aliased_images,
    // overlapping_images, the Alias, BadOverlap and IsRescalable flags), and nothing from here to the copy loop reads
    // them: not the covering-clear test, RefreshContents, TrackImage, TransitionImageLayout, ScaleUp or ScaleDown.
    // can_rescale was computed above from the siblings. It stays after the ignored overlaps are deleted, as before.
    ImageBase& new_image_base = new_image;
    for (const ImageId aliased_id : join_right_aliased_ids) {
        ImageBase& aliased = slot_images[aliased_id];
        size_t alias_index = new_image_base.aliased_images.size();
        if (!AddImageAlias(new_image_base, aliased, new_image_id, aliased_id)) {
            continue;
        }
        join_alias_indices.emplace(aliased_id, alias_index);
        new_image.flags |= ImageFlagBits::Alias;
    }
    for (const ImageId aliased_id : join_left_aliased_ids) {
        ImageBase& aliased = slot_images[aliased_id];
        size_t alias_index = new_image_base.aliased_images.size();
        if (!AddImageAlias(aliased, new_image_base, aliased_id, new_image_id)) {
            continue;
        }
        join_alias_indices.emplace(aliased_id, alias_index);
        new_image.flags |= ImageFlagBits::Alias;
    }
    for (const ImageId aliased_id : join_bad_overlap_ids) {
        ImageBase& aliased = slot_images[aliased_id];
        aliased.overlapping_images.push_back(new_image_id);
        new_image.overlapping_images.push_back(aliased_id);
        if (aliased.info.resources.levels == 1 && aliased.info.block.depth == 0 &&
            aliased.overlapping_images.size() > 1) {
            aliased.flags |= ImageFlagBits::BadOverlap;
        }
        if (new_image.info.resources.levels == 1 && new_image.info.block.depth == 0 &&
            new_image.overlapping_images.size() > 1) {
            new_image.flags |= ImageFlagBits::BadOverlap;
        }
    }

    // TODO: Only upload what we need
    const bool receives_contents = !join_copies_to_do.empty() || !join_left_aliased_ids.empty() ||
                                   !join_right_aliased_ids.empty();
    const bool created_by_covering_clear =
        IsCreatedByCoveringClear(target, new_image, receives_contents);
    // P-2a (docs/ocarina-walk-design.md 39, 41.2): an alias copy that the copy loop below runs, with the copies
    // AddImageAlias made above, writes every texel of the new image; the upload would be overwritten before anything
    // reads it. The covering clear keeps priority. Not when the upload is deferred (an asynchronous decode lands after
    // the copies and overwrites them).
    const bool whole_alias_copy = JoinHasWholeAliasCopy(new_image);
    const bool whole_overlap_copy =
        !whole_alias_copy && (!can_rescale || new_image.info.resources.levels == 1) &&
        new_info.num_samples == 1 && JoinHasWholeOverlapCopy(new_image);
    const AliasCover::Upload upload =
        AliasCover::DecideUpload(created_by_covering_clear, whole_alias_copy || whole_overlap_copy,
                                 True(new_image.flags & ImageFlagBits::AsynchronousDecode));
    if (upload != AliasCover::Upload::Guest) {
        // A render target created for a clear that writes every byte of it, with no overlap or alias to receive
        // from (docs/gpu-contract-inventory.md 7.10.11, step 1), or an image an alias copy writes whole (P-2a): the
        // guest bytes would all be overwritten before anything reads the image, so they are not uploaded. The image
        // leaves here as it does after an upload: not modified by the CPU, tracked, and initialized on the host (the
        // call the MSAA branch of RefreshContents makes), so that the rescale that may come before the clear or the
        // copy is recorded copies from a valid, if undefined, image. The decision is of this instant only; nothing is
        // kept on the image.
        ArmQuietPages(new_image_id, new_image); // docs/draw-path-plan.md 20.1, as in RefreshContents
        new_image.flags &= ~ImageFlagBits::CpuModified;
        TrackImage(new_image, new_image_id);
        runtime.TransitionImageLayout(new_image);
    } else {
        RefreshContents(new_image, new_image_id);
    }

    if (can_rescale) {
        ScaleUp(new_image);
    } else {
        ScaleDown(new_image);
    }

    std::ranges::sort(join_copies_to_do, [this](const JoinCopy& lhs, const JoinCopy& rhs) {
        const ImageBase& lhs_image = slot_images[lhs.id];
        const ImageBase& rhs_image = slot_images[rhs.id];
        return lhs_image.modification_tick < rhs_image.modification_tick;
    });

    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Upload, VideoCommon::BackStatsSelection::Level::Full) && new_image.guest_size_bytes >= (1ULL << 20)) {
        NoteJoinForStats(new_image, target, upload, whole_alias_copy);
    }

    for (const auto& copy_object : join_copies_to_do) {
        Image& overlap = slot_images[copy_object.id];
        if (copy_object.is_alias) {
            if (!overlap.IsSafeGpuCopy()) {
                continue;
            }
            if (overlap.info.num_samples != new_image.info.num_samples) {
                continue;
            }
            const auto alias_pointer = join_alias_indices.find(copy_object.id);
            if (alias_pointer == join_alias_indices.end()) {
                continue;
            }
            const AliasedImage& aliased = new_image.aliased_images[alias_pointer->second];
            CopyImage(new_image_id, aliased.id, aliased.copies);
            new_image.modification_tick = overlap.modification_tick;
            continue;
        }
        if (True(overlap.flags & ImageFlagBits::GpuModified)) {
            const bool was_modified = True(new_image.flags & ImageFlagBits::GpuModified);
            new_image.flags |= ImageFlagBits::GpuModified;
            if (image_read_traps && !was_modified) [[unlikely]] {
                ArmImageReadTraps(new_image_id, new_image); // docs/critical-path-study.md 10.164: the join
            }
            const auto& resolution = Settings::values.resolution_info;
            const SubresourceBase base = new_image.TryFindBase(overlap.gpu_addr).value();
            const u32 up_scale = can_rescale ? resolution.up_scale : 1;
            const u32 down_shift = can_rescale ? resolution.down_shift : 0;
            auto copies = MakeShrinkImageCopies(new_info, overlap.info, base, up_scale, down_shift);
            if (overlap.info.num_samples != new_image.info.num_samples) {
                runtime.CopyImageMSAA(new_image, overlap, copies);
            } else {
                runtime.CopyImage(new_image, overlap, copies);
            }
            new_image.modification_tick = overlap.modification_tick;
        }
        if (True(overlap.flags & ImageFlagBits::Tracked)) {
            UntrackImage(overlap, copy_object.id);
        }
        UnregisterImage(copy_object.id, live_incoming);
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) {
            delete_path_stats = ResolveStats::DeleteOverlapResolved;
        }
        DeleteImage(copy_object.id);
    }

    if (created_by_covering_clear) {
        // Here and not where the image was initialized: the loops above still read the ids of the overlaps, and a
        // contained image is usually one of them. The new image is not registered yet, so it is not a candidate.
        DiscardContainedImages(*target, new_image_id);
    }
    RegisterImage(new_image_id);
    if (confirmed_gpu_images_active && True(slot_images[new_image_id].flags & ImageFlagBits::GpuModified)) [[unlikely]] {
        TryPublishConfirmedGpuImage(new_image_id, slot_images[new_image_id]);
    }
    if (True(slot_images[new_image_id].flags & ImageFlagBits::Sparse)) {
        // 10.163 ([D] of U3): RegisterImage translated the sparse image again; what the preliminary mapping above made
        // live and no registered view holds now (a remap in between) goes off with the retire position.
        LiveImage::DropLeftover(session_page_ledger, LiveImageTable{*this}, live_incoming, live_image_scratch);
    }
    return new_image_id;
}

template <class P>
void TextureCache<P>::DiscardContainedImages(const RenderTargetRequest& target,
                                             ImageId new_image_id) {
    if (!Core::Policy::Session().discard_contained_images) {
        return;
    }
    const u64 new_begin = slot_images[new_image_id].cpu_addr;
    const u64 new_end = slot_images[new_image_id].cpu_addr_end;
    const DiscardedRanges::Shape new_shape = DiscardShape(slot_images[new_image_id].info, new_begin);
    // An image bound as another target of the framebuffer being resolved is alive, whatever its range; deleting it
    // would also make UpdateRenderTargets create it again, and two targets with the same range would delete each
    // other without end. The view this target replaces (its own slot) is not a reason to keep.
    const auto bound_elsewhere = [&](ImageId image_id) {
        const auto is_view_of = [&](ImageViewId view_id) {
            return view_id && view_id != NULL_IMAGE_VIEW_ID &&
                   slot_image_views[view_id].image_id == image_id;
        };
        for (size_t index = 0; index < NUM_RT; ++index) {
            if ((target.is_depth_stencil || index != target.color_index) &&
                is_view_of(render_targets.color_buffer_ids[index])) {
                return true;
            }
        }
        return !target.is_depth_stencil && is_view_of(render_targets.depth_buffer_id);
    };
    boost::container::small_vector<ImageId, 16> contained;
    ForEachImageInRegion(new_begin, new_end - new_begin, [&](ImageId image_id, ImageBase& image) {
        if (!ClearCover::Discardable(DiscardCandidate(image.flags))) {
            return;
        }
        if (ClearCover::RangeInside(image.cpu_addr, image.cpu_addr_end, new_begin, new_end)) {
            contained.push_back(image_id);
        }
    });
    const bool stats = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full); // the full P8 line (3.38)
    bool recorded = false;
    for (const ImageId image_id : contained) {
        if (bound_elsewhere(image_id)) {
            if (stats) {
                BackStats::Add(BackStats::shared.contained_kept_bound, 1);
            }
            continue;
        }
        Image& image = slot_images[image_id];
        // Recorded before it is deleted, and not deleted if it cannot be recorded: a discard nobody can alarm on
        // is not allowed.
        if (!discarded_ranges.Add(image.cpu_addr, image.cpu_addr_end,
                                  DiscardShape(image.info, image.cpu_addr), new_shape)) {
            const u64 refused = DiscardWatch::counters.refused_full.fetch_add(1, std::memory_order_relaxed) + 1;
            if (refused == 1) {
                LOG_ERROR(HW_GPU,
                          "[ContainedImages] the record of discarded ranges is full ({} ranges): images inside a "
                          "new render target are kept from now on wherever they would need a new range, as with "
                          "contained_images=keep. First one kept: {:#x}..{:#x}",
                          DiscardedRanges::Set::MaxIntervals, image.cpu_addr, image.cpu_addr_end);
            }
            if (stats) {
                BackStats::Add(BackStats::shared.contained_refused_full, 1);
            }
            continue;
        }
        if (stats) {
            BackStats::Add(BackStats::shared.contained_discarded_bytes, image.guest_size_bytes);
            delete_path_stats = ResolveStats::DeleteContained;
        }
        if (True(image.flags & ImageFlagBits::Tracked)) {
            UntrackImage(image, image_id);
        }
        // Called by JoinImages before it registers the new image, which is live already (U3): it is incoming here too.
        UnregisterImage(image_id, live_incoming);
        DeleteImage(image_id);
        recorded = true;
    }
    if (recorded) {
        // For the readers outside this cache (observation 2): from here on a command read inside these ranges
        // alarms. A read before this point read the memory of a moment when the images still existed and had not
        // been written back either.
        DiscardWatch::Publish(discarded_ranges);
    }
}

template <class P>
std::optional<typename TextureCache<P>::BlitImages> TextureCache<P>::GetBlitImages(
    const Tegra::Engines::Fermi2D::Surface& dst, const Tegra::Engines::Fermi2D::Surface& src,
    const Tegra::Engines::Fermi2D::Config& copy) {

    // Statistics (P8, metric 13): the images this blit creates were created by a blit.
    const ResolveStats::CreatePathScope path{create_path_stats, ResolveStats::CreatedBlit};
    constexpr auto FIND_OPTIONS = RelaxedOptions::Samples;
    const GPUVAddr dst_addr = dst.Address();
    const GPUVAddr src_addr = src.Address();
    ImageInfo dst_info(dst);
    ImageInfo src_info(src);
    const bool can_be_depth_blit =
        dst_info.format == src_info.format && copy.filter == Tegra::Engines::Fermi2D::Filter::Point;
    ImageId dst_id;
    ImageId src_id;
    RelaxedOptions try_options = FIND_OPTIONS;
    if (can_be_depth_blit) {
        try_options |= RelaxedOptions::Format;
    }
    do {
        has_deleted_images = false;
        src_id = FindImage(src_info, src_addr, try_options);
        dst_id = FindImage(dst_info, dst_addr, try_options);
        if (!copy.must_accelerate) {
            do {
                if (!src_id && !dst_id) {
                    return std::nullopt;
                }
                if (src_id && True(slot_images[src_id].flags & ImageFlagBits::GpuModified)) {
                    break;
                }
                if (dst_id && True(slot_images[dst_id].flags & ImageFlagBits::GpuModified)) {
                    break;
                }
                return std::nullopt;
            } while (false);
        }
        const ImageBase* const src_image = src_id ? &slot_images[src_id] : nullptr;
        if (src_image && src_image->info.num_samples > 1) {
            RelaxedOptions find_options{FIND_OPTIONS | RelaxedOptions::ForceBrokenViews};
            src_id = FindOrInsertImage(src_info, src_addr, find_options);
            dst_id = FindOrInsertImage(dst_info, dst_addr, find_options);
            if (has_deleted_images) {
                continue;
            }
            break;
        }
        if (can_be_depth_blit) {
            const ImageBase* const dst_image = dst_id ? &slot_images[dst_id] : nullptr;
            DeduceBlitImages(dst_info, src_info, dst_image, src_image);
            if (GetFormatType(dst_info.format) != GetFormatType(src_info.format)) {
                continue;
            }
        }
        if (!src_id) {
            src_id = InsertImage(src_info, src_addr, RelaxedOptions{});
        }
        if (!dst_id) {
            dst_id = InsertImage(dst_info, dst_addr, RelaxedOptions{});
        }
    } while (has_deleted_images);
    const ImageBase& src_image = slot_images[src_id];
    const ImageBase& dst_image = slot_images[dst_id];
    const bool native_bgr = runtime.HasNativeBgr();
    if (GetFormatType(dst_info.format) != GetFormatType(dst_image.info.format) ||
        GetFormatType(src_info.format) != GetFormatType(src_image.info.format) ||
        !VideoCore::Surface::IsViewCompatible(dst_info.format, dst_image.info.format, false,
                                              native_bgr) ||
        !VideoCore::Surface::IsViewCompatible(src_info.format, src_image.info.format, false,
                                              native_bgr)) {
        // Make sure the images match the expected format.
        do {
            has_deleted_images = false;
            src_id = FindOrInsertImage(src_info, src_addr, RelaxedOptions{});
            dst_id = FindOrInsertImage(dst_info, dst_addr, RelaxedOptions{});
        } while (has_deleted_images);
    }
    return {BlitImages{
        .dst_id = dst_id,
        .src_id = src_id,
        .dst_format = dst_info.format,
        .src_format = src_info.format,
    }};
}

template <class P>
ImageId TextureCache<P>::FindDMAImage(const ImageInfo& info, GPUVAddr gpu_addr) {
    const std::optional<DAddr> cpu_addr =
        ImageCpuAddress(gpu_addr, CalculateGuestSizeInBytes(info));
    if (!cpu_addr) {
        return ImageId{};
    }
    ImageId image_id{};
    boost::container::small_vector<ImageId, 8> image_ids;
    const auto lambda = [&](ImageId existing_image_id, ImageBase& existing_image) {
        if (True(existing_image.flags & ImageFlagBits::Remapped)) {
            return false;
        }
        if (info.type == ImageType::Linear || existing_image.info.type == ImageType::Linear)
            [[unlikely]] {
            const bool strict_size = True(existing_image.flags & ImageFlagBits::Strong);
            const ImageInfo& existing = existing_image.info;
            if (existing_image.gpu_addr == gpu_addr && existing.type == info.type &&
                existing.pitch == info.pitch &&
                IsPitchLinearSameSize(existing, info, strict_size) &&
                IsViewCompatible(existing.format, info.format, false, true)) {
                image_id = existing_image_id;
                image_ids.push_back(existing_image_id);
                return true;
            }
        } else if (IsSubCopy(info, existing_image, gpu_addr)) {
            image_id = existing_image_id;
            image_ids.push_back(existing_image_id);
            return true;
        }
        return false;
    };
    const u64 size_bytes = CalculateGuestSizeInBytes(info);
    if (channel_state->sparse_page_table != nullptr && !channel_state->sparse_page_table->empty()) {
        ForEachSparseImageInRegion(channel_state->gpu_memory.GetID(), gpu_addr, size_bytes, lambda);
    }
    const bool use_sparse_table_only =
        *cpu_addr < ~(1ULL << 40) && size_bytes >= 16_MiB &&
        !gpu_memory->IsContinuousRange(gpu_addr, size_bytes);
    if (!image_id && !use_sparse_table_only) {
        ForEachImageInRegion(*cpu_addr, size_bytes, lambda);
    }
    if (image_ids.size() <= 1) [[likely]] {
        return image_id;
    }
    auto image_ids_compare = [this](ImageId a, ImageId b) {
        auto& image_a = slot_images[a];
        auto& image_b = slot_images[b];
        return image_a.modification_tick < image_b.modification_tick;
    };
    return *std::ranges::max_element(image_ids, image_ids_compare);
}

template <class P>
std::pair<u32, u32> TextureCache<P>::PrepareDmaImage(ImageId dst_id, GPUVAddr base_addr,
                                                     bool mark_as_modified) {
    const auto& image = slot_images[dst_id];
    const auto base = image.TryFindBase(base_addr);
    PrepareImage(dst_id, mark_as_modified, false);
    auto& new_image = slot_images[dst_id];
    if (new_image.lru_touched_tick != frame_tick) {
        new_image.lru_touched_tick = frame_tick;
        lru_cache.Touch(new_image.lru_index, frame_tick);
    }
    return std::make_pair(base->level, base->layer);
}

template <class P>
SamplerId TextureCache<P>::FindSampler(const TSCEntry& config, bool compute) {
    if (std::ranges::all_of(config.raw, [](u64 value) { return value == 0; })) {
        return NULL_SAMPLER_ID;
    }
    const auto [pair, is_new] = channel_state->samplers.try_emplace(config);
    if (is_new) {
        pair->second = slot_samplers.insert(runtime, config);
    }
    return pair->second;
}

template <class P>
ImageViewId TextureCache<P>::FindColorBuffer(size_t index) {
    const auto& regs = maxwell3d->regs;
    if (index >= regs.rt_control.count) {
        return ImageViewId{};
    }
    const auto& rt = regs.rt[index];
    const GPUVAddr gpu_addr = rt.Address();
    if (gpu_addr == 0) {
        return ImageViewId{};
    }
    if (rt.format == Tegra::RenderTargetFormat::NONE) {
        return ImageViewId{};
    }
    const ImageInfo info(regs.rt[index], regs.anti_alias_samples_mode);
    return FindRenderTargetView(info, gpu_addr,
                                RenderTargetRequest{render_target_clear, false, static_cast<u32>(index)});
}

template <class P>
ImageViewId TextureCache<P>::FindDepthBuffer() {
    const auto& regs = maxwell3d->regs;
    if (!regs.zeta_enable) {
        return ImageViewId{};
    }
    const GPUVAddr gpu_addr = regs.zeta.Address();
    if (gpu_addr == 0) {
        return ImageViewId{};
    }
    ImageInfo info(regs.zeta, regs.zeta_size, regs.anti_alias_samples_mode);
    // EXP68: self-verifying exact scissor width for depth clears whose register width is padded
    // to a 64-byte pitch boundary while the clear scissor and subsequent draw use the real width.
    if (render_target_clear == nullptr) {
        if (const auto it = clear_exact_pending.find(gpu_addr); it != clear_exact_pending.end()) {
            if (info.size.width != it->second.first || info.size.height != it->second.second) {
                clear_exact_unsafe.insert(gpu_addr);
            }
            clear_exact_pending.erase(it);
        }
    } else if (RtChurnEnabled() && regs.clear_surface.Z && regs.clear_control.use_scissor != 0 &&
               RelocationShaped(info) && !clear_exact_unsafe.contains(gpu_addr)) {
        const auto& scissor = regs.scissor_test[0];
        const u32 bytes = VideoCore::Surface::BytesPerBlock(info.format);
        const u32 scissor_width = scissor.max_x;
        if (scissor.min_x == 0 && scissor.min_y == 0 && scissor.max_y >= info.size.height &&
            scissor_width != 0 && scissor_width < info.size.width && bytes != 0 &&
            Common::AlignUp(scissor_width * bytes, 64U) ==
                Common::AlignUp(info.size.width * bytes, 64U)) {
            info.size.width = scissor_width;
            clear_exact_pending[gpu_addr] = {info.size.width, info.size.height};
            ++rt_churn_clear_exact;
        }
    }
    return FindRenderTargetView(info, gpu_addr, RenderTargetRequest{render_target_clear, true, 0});
}

template <class P>
ImageViewId TextureCache<P>::FindRenderTargetView(const ImageInfo& info, GPUVAddr gpu_addr,
                                                  const RenderTargetRequest& target) {
    ImageId image_id{};
    bool delete_state = has_deleted_images;
    do {
        has_deleted_images = false;
        image_id = FindOrInsertImage(info, gpu_addr, RelaxedOptions{}, &target);
        delete_state |= has_deleted_images;
    } while (has_deleted_images);
    has_deleted_images = delete_state;
    if (!image_id) {
        return NULL_IMAGE_VIEW_ID;
    }
    Image& image = slot_images[image_id];
    const ImageViewType view_type = RenderTargetImageViewType(info);
    SubresourceBase base;
    if (image.info.type == ImageType::Linear) {
        base = SubresourceBase{.level = 0, .layer = 0};
    } else {
        base = image.TryFindBase(gpu_addr).value();
    }
    const s32 layers = image.info.type == ImageType::e3D ? info.size.depth : info.resources.layers;
    const SubresourceRange range{
        .base = base,
        .extent = {.levels = 1, .layers = layers},
    };
    return FindOrEmplaceImageView(image_id, ImageViewInfo(view_type, info.format, range));
}

template <class P>
template <typename Func>
void TextureCache<P>::ForEachImageInRegion(DAddr cpu_addr, size_t size, Func&& func) {
    using FuncReturn = typename std::invoke_result<Func, ImageId, Image&>::type;
    constexpr bool BOOL_BREAK = std::is_same_v<FuncReturn, bool>;
    boost::container::small_vector<ImageId, 32> images;
    boost::container::small_vector<ImageMapId, 32> maps;
    ForEachCPUPage(cpu_addr, size, [this, &images, &maps, cpu_addr, size, func](u64 page) {
        const auto it = page_table.find(page);
        if (it == page_table.end()) {
            if constexpr (BOOL_BREAK) {
                return false;
            } else {
                return;
            }
        }
        for (const ImageMapId map_id : it->second) {
            ImageMapView& map = slot_map_views[map_id];
            if (map.picked) {
                continue;
            }
            if (!map.Overlaps(cpu_addr, size)) {
                continue;
            }
            map.picked = true;
            maps.push_back(map_id);
            Image& image = slot_images[map.image_id];
            if (True(image.flags & ImageFlagBits::Picked)) {
                continue;
            }
            image.flags |= ImageFlagBits::Picked;
            images.push_back(map.image_id);
            if constexpr (BOOL_BREAK) {
                if (func(map.image_id, image)) {
                    return true;
                }
            } else {
                func(map.image_id, image);
            }
        }
        if constexpr (BOOL_BREAK) {
            return false;
        }
    });
    for (const ImageId image_id : images) {
        slot_images[image_id].flags &= ~ImageFlagBits::Picked;
    }
    for (const ImageMapId map_id : maps) {
        slot_map_views[map_id].picked = false;
    }
}

template <class P>
template <typename Func>
void TextureCache<P>::ForEachImageInRegionGPU(size_t as_id, GPUVAddr gpu_addr, size_t size,
                                              Func&& func) {
    using FuncReturn = typename std::invoke_result<Func, ImageId, Image&>::type;
    constexpr bool BOOL_BREAK = std::is_same_v<FuncReturn, bool>;
    boost::container::small_vector<ImageId, 8> images;
    auto storage_id = getStorageID(as_id);
    if (!storage_id) {
        return;
    }
    auto& gpu_page_table = gpu_page_table_storage[*storage_id * 2];
    ForEachGPUPage(gpu_addr, size,
                   [this, &gpu_page_table, &images, gpu_addr, size, func](u64 page) {
                       const auto it = gpu_page_table.find(page);
                       if (it == gpu_page_table.end()) {
                           if constexpr (BOOL_BREAK) {
                               return false;
                           } else {
                               return;
                           }
                       }
                       for (const ImageId image_id : it->second) {
                           Image& image = slot_images[image_id];
                           if (True(image.flags & ImageFlagBits::Picked)) {
                               continue;
                           }
                           if (!image.OverlapsGPU(gpu_addr, size)) {
                               continue;
                           }
                           image.flags |= ImageFlagBits::Picked;
                           images.push_back(image_id);
                           if constexpr (BOOL_BREAK) {
                               if (func(image_id, image)) {
                                   return true;
                               }
                           } else {
                               func(image_id, image);
                           }
                       }
                       if constexpr (BOOL_BREAK) {
                           return false;
                       }
                   });
    for (const ImageId image_id : images) {
        slot_images[image_id].flags &= ~ImageFlagBits::Picked;
    }
}

template <class P>
template <typename Func>
void TextureCache<P>::ForEachSparseImageInRegion(size_t as_id, GPUVAddr gpu_addr, size_t size,
                                                 Func&& func) {
    using FuncReturn = typename std::invoke_result<Func, ImageId, Image&>::type;
    constexpr bool BOOL_BREAK = std::is_same_v<FuncReturn, bool>;
    boost::container::small_vector<ImageId, 8> images;
    auto storage_id = getStorageID(as_id);
    if (!storage_id) {
        return;
    }
    auto& sparse_page_table = gpu_page_table_storage[*storage_id * 2 + 1];
    ForEachGPUPage(gpu_addr, size,
                   [this, &sparse_page_table, &images, gpu_addr, size, func](u64 page) {
                       const auto it = sparse_page_table.find(page);
                       if (it == sparse_page_table.end()) {
                           if constexpr (BOOL_BREAK) {
                               return false;
                           } else {
                               return;
                           }
                       }
                       for (const ImageId image_id : it->second) {
                           Image& image = slot_images[image_id];
                           if (True(image.flags & ImageFlagBits::Picked)) {
                               continue;
                           }
                           if (!image.OverlapsGPU(gpu_addr, size)) {
                               continue;
                           }
                           image.flags |= ImageFlagBits::Picked;
                           images.push_back(image_id);
                           if constexpr (BOOL_BREAK) {
                               if (func(image_id, image)) {
                                   return true;
                               }
                           } else {
                               func(image_id, image);
                           }
                       }
                       if constexpr (BOOL_BREAK) {
                           return false;
                       }
                   });
    for (const ImageId image_id : images) {
        slot_images[image_id].flags &= ~ImageFlagBits::Picked;
    }
}

template <class P>
template <typename Func>
void TextureCache<P>::ForEachSparseSegment(ImageBase& image, Func&& func) {
    using FuncReturn = typename std::invoke_result<Func, GPUVAddr, DAddr, size_t>::type;
    constexpr bool RETURNS_BOOL = std::is_same_v<FuncReturn, bool>;
    const auto segments = gpu_memory->GetSubmappedRange(image.gpu_addr, image.guest_size_bytes);
    for (const auto& [gpu_addr, size] : segments) {
        const std::optional<DAddr> cpu_addr = gpu_memory->GpuToCpuAddress(gpu_addr);
        if (!cpu_addr) [[unlikely]] {
            // A segment that no longer translates is skipped, counted, instead of an ASSERT and a
            // dereference of the empty optional; the next segments are still visited
            // (xLichx 4a558454).
            static Common::LogBudget budget;
            const Common::LogBudget::Note note = budget.Next();
            if (note.log) {
                LOG_WARNING(HW_GPU, "sparse texture segment {:#x}+{:#x} without a device address: skipped (image {:#x}, total {})",
                            gpu_addr, size, image.gpu_addr, note.total);
            }
            continue;
        }
        if constexpr (RETURNS_BOOL) {
            if (func(gpu_addr, *cpu_addr, size)) {
                break;
            }
        } else {
            func(gpu_addr, *cpu_addr, size);
        }
    }
}

template <class P>
ImageViewId TextureCache<P>::FindOrEmplaceImageView(ImageId image_id, const ImageViewInfo& info) {
    Image& image = slot_images[image_id];
    if (const ImageViewId image_view_id = image.FindView(info); image_view_id) {
        return image_view_id;
    }
    const ImageViewId image_view_id = slot_image_views.insert(runtime, info, image_id, image, slot_images);
    image.InsertView(info, image_view_id);
    return image_view_id;
}

template <class P>
void TextureCache<P>::RegisterImage(ImageId image_id) {
    ImageBase& image = slot_images[image_id];
    ASSERT_MSG(False(image.flags & ImageFlagBits::Registered),
               "Trying to register an already registered image");
    image.flags |= ImageFlagBits::Registered;
    ++bank_generation; // New image: overlaps and aliases of existing images may have changed
    // docs/draw-path-plan.md 20.1: an image starts CpuModified, which is quiet, so this changes nothing today; it keeps the
    // bits honest should an image ever be registered in another state. Under the cache lock; a sparse image arms its
    // segments below.
    if (False(image.flags & ImageFlagBits::Sparse)) {
        ArmSessionQuietPages(QuietOwner::Texture, image.cpu_addr, image.guest_size_bytes);
    }
    // docs/draw-path-plan.md 29.4 (PD-2 E4d, render_thread=on): the pages that ever held an image (E's stream-write guard
    // catches the render thread up before writing them), and the declared leftover: an image registered while a posted
    // packet plays, over a page E wrote after that packet, takes E's later bytes (counted, logged the first times).
    if (RenderPages::ImageRegistered(image.cpu_addr, image.guest_size_bytes)) [[unlikely]] {
        static std::atomic<u32> logged{};
        if (logged.fetch_add(1, std::memory_order_relaxed) < 8) {
            LOG_WARNING(HW_GPU,
                        "[RenderThread] read ahead (render_thread=on, declared leftover): image at {:#x} ({} bytes) "
                        "registered over a page written after its draw was posted",
                        image.cpu_addr, image.guest_size_bytes);
        }
    }
    total_used_memory += AccountedImageSize(image);
    image.lru_index = lru_cache.Insert(image_id, frame_tick);
    image.lru_touched_tick = frame_tick;

    ForEachGPUPage(image.gpu_addr, image.guest_size_bytes, [this, image_id](u64 page) {
        (*channel_state->gpu_page_table)[page].push_back(image_id);
    });
    if (False(image.flags & ImageFlagBits::Sparse)) {
        if (confirmed_gpu_images_active) [[unlikely]] {
            confirmed_gpu_images.EvictRange(image.cpu_addr, image.guest_size_bytes);
            if (gpu_memory != nullptr) {
                confirmed_gpu_images.EvictGpuRange(gpu_memory->GetID(), image.gpu_addr, image.guest_size_bytes);
            }
        }
        auto map_id =
            slot_map_views.insert(image.gpu_addr, image.cpu_addr, image.guest_size_bytes, image_id);
        ForEachCPUPage(image.cpu_addr, image.guest_size_bytes,
                       [this, map_id](u64 page) { page_table[page].push_back(map_id); });
        image.map_view_id = map_id;
        // docs/critical-path-study.md 10.140 (U3): the image's pages are live while it is registered.
        LiveImage::Arrive(session_page_ledger, LiveImageTable{*this}, image_id, true, live_image_scratch,
                          live_registered);
        if (True(image.flags & ImageFlagBits::GpuModified)) {
            NoteGpuModifiedPages(image_id, image);
        }
        return;
    }
    boost::container::small_vector<ImageViewId, 16> sparse_maps;
    ForEachSparseSegment(
        image, [this, image_id, &sparse_maps](GPUVAddr gpu_addr, DAddr cpu_addr, size_t size) {
            // docs/draw-path-plan.md 20.1, and the texture owner (docs/critical-path-study.md 10.126)
            ArmSessionQuietPages(QuietOwner::Texture, cpu_addr, size);
            if (confirmed_gpu_images_active) [[unlikely]] {
                confirmed_gpu_images.EvictRange(cpu_addr, size);
                if (gpu_memory != nullptr) {
                    confirmed_gpu_images.EvictGpuRange(gpu_memory->GetID(), gpu_addr, size);
                }
            }
            auto map_id = slot_map_views.insert(gpu_addr, cpu_addr, size, image_id);
            ForEachCPUPage(cpu_addr, size,
                           [this, map_id](u64 page) { page_table[page].push_back(map_id); });
            sparse_maps.push_back(map_id);
        });
    sparse_views.emplace(image_id, std::move(sparse_maps));
    ForEachGPUPage(image.gpu_addr, image.guest_size_bytes, [this, image_id](u64 page) {
        (*channel_state->sparse_page_table)[page].push_back(image_id);
    });
    // U3: a sparse image is live by the segments just recorded, which translate to unrelated device pages (the sticky
    // mark above takes the contiguous range, 10.140's finding).
    LiveImage::Arrive(session_page_ledger, LiveImageTable{*this}, image_id, true, live_image_scratch, live_registered);
    if (True(image.flags & ImageFlagBits::GpuModified)) {
        NoteGpuModifiedPages(image_id, image);
    }
}

template <class P>
void TextureCache<P>::UnregisterImage(ImageId image_id, std::span<const LiveImage::Range> incoming) {
    Image& image = slot_images[image_id];
    ASSERT_MSG(True(image.flags & ImageFlagBits::Registered),
               "Trying to unregister an already registered image");
    // docs/critical-path-study.md 10.140 (U3) with 10.151: while the table still lists the image, each page no other
    // registered view (nor `incoming`) touches takes the retire position, then goes off. A sparse image leaves by the
    // segments its register recorded, not by the GPU mapping now.
    LiveImage::Leave(session_page_ledger, LiveImageTable{*this}, image_id, incoming, live_image_scratch);
    image.flags &= ~ImageFlagBits::Registered;
    BumpBlitProofRevokeEpoch();
    if (confirmed_gpu_images_active) [[unlikely]] {
        confirmed_gpu_images.EvictImage(image_id.Value());
    }
    image.flags &= ~ImageFlagBits::BadOverlap;
    ++bank_generation;
    lru_cache.Free(image.lru_index);
    image.lru_touched_tick = ~u64{0};
    const auto& clear_page_table =
        [image_id](u64 page, ::Common::unordered_map<u64, std::vector<ImageId>, Common::IdentityHash<u64>>& selected_page_table) {
            const auto page_it = selected_page_table.find(page);
            if (page_it == selected_page_table.end()) {
                ASSERT_MSG(false, "Unregistering unregistered page={:#x}", page << YUZU_PAGEBITS);
                return;
            }
            std::vector<ImageId>& image_ids = page_it->second;
            const auto vector_it = std::ranges::find(image_ids, image_id);
            if (vector_it == image_ids.end()) {
                ASSERT_MSG(false, "Unregistering unregistered image in page={:#x}",
                           page << YUZU_PAGEBITS);
                return;
            }
            image_ids.erase(vector_it);
        };
    ForEachGPUPage(image.gpu_addr, image.guest_size_bytes, [this, &clear_page_table](u64 page) {
        clear_page_table(page, (*channel_state->gpu_page_table));
    });
    if (False(image.flags & ImageFlagBits::Sparse)) {
        const auto map_id = image.map_view_id;
        ForEachCPUPage(image.cpu_addr, image.guest_size_bytes, [this, map_id](u64 page) {
            const auto page_it = page_table.find(page);
            if (page_it == page_table.end()) {
                ASSERT_MSG(false, "Unregistering unregistered page={:#x}", page << YUZU_PAGEBITS);
                return;
            }
            std::vector<ImageMapId>& image_map_ids = page_it->second;
            const auto vector_it = std::ranges::find(image_map_ids, map_id);
            if (vector_it == image_map_ids.end()) {
                ASSERT_MSG(false, "Unregistering unregistered image in page={:#x}",
                           page << YUZU_PAGEBITS);
                return;
            }
            image_map_ids.erase(vector_it);
        });
        slot_map_views.erase(map_id);
        return;
    }
    ForEachGPUPage(image.gpu_addr, image.guest_size_bytes, [this, &clear_page_table](u64 page) {
        clear_page_table(page, (*channel_state->sparse_page_table));
    });
    auto it = sparse_views.find(image_id);
    ASSERT(it != sparse_views.end());
    auto& sparse_maps = it->second;
    for (auto& map_view_id : sparse_maps) {
        const auto& map_range = slot_map_views[map_view_id];
        const DAddr cpu_addr = map_range.cpu_addr;
        const std::size_t size = map_range.size;
        ForEachCPUPage(cpu_addr, size, [this, image_id](u64 page) {
            const auto page_it = page_table.find(page);
            if (page_it == page_table.end()) {
                ASSERT_MSG(false, "Unregistering unregistered page={:#x}", page << YUZU_PAGEBITS);
                return;
            }
            std::vector<ImageMapId>& image_map_ids = page_it->second;
            auto vector_it = image_map_ids.begin();
            while (vector_it != image_map_ids.end()) {
                ImageMapView& map = slot_map_views[*vector_it];
                if (map.image_id != image_id) {
                    vector_it++;
                    continue;
                }
                if (!map.picked) {
                    map.picked = true;
                }
                vector_it = image_map_ids.erase(vector_it);
            }
        });
        slot_map_views.erase(map_view_id);
    }
    sparse_views.erase(it);
}

template <class P>
void TextureCache<P>::TrackImage(ImageBase& image, ImageId image_id) {
    ASSERT(False(image.flags & ImageFlagBits::Tracked));
    image.flags |= ImageFlagBits::Tracked;
    if (False(image.flags & ImageFlagBits::Sparse)) {
        if (image.cpu_addr < ~(1ULL << 40)) {
            device_memory.UpdatePagesCachedCount(image.cpu_addr, image.guest_size_bytes, 1);
        }
    } else if (True(image.flags & ImageFlagBits::Registered)) {
        auto it = sparse_views.find(image_id);
        ASSERT(it != sparse_views.end());
        auto& sparse_maps = it->second;
        for (auto& map_view_id : sparse_maps) {
            const auto& map = slot_map_views[map_view_id];
            const DAddr cpu_addr = map.cpu_addr;
            const std::size_t size = map.size;
            device_memory.UpdatePagesCachedCount(cpu_addr, size, 1);
        }
    } else {
        ForEachSparseSegment(image,
                             [this]([[maybe_unused]] GPUVAddr gpu_addr, DAddr cpu_addr, size_t size) {
                                 device_memory.UpdatePagesCachedCount(cpu_addr, size, 1);
                             });
    }
    if (image_read_traps && True(image.flags & ImageFlagBits::GpuModified)) [[unlikely]] {
        // GR2 gate: UntrackImage (WriteMemory / UnmapGPUMemory) uncaches pages and clears Memory::read_trap_pages
        // while keeping GpuModified set. Re-arm here on re-track so RefreshContents -> TrackImage -> MarkModification
        // never leaves a GPU-modified image unarmed.
        ArmImageReadTraps(image_id, image);
    }
}

template <class P>
void TextureCache<P>::UntrackImage(ImageBase& image, ImageId image_id) {
    ASSERT(True(image.flags & ImageFlagBits::Tracked));
    image.flags &= ~ImageFlagBits::Tracked;
    if (False(image.flags & ImageFlagBits::Sparse)) {
        if (image.cpu_addr < ~(1ULL << 40)) {
            device_memory.UpdatePagesCachedCount(image.cpu_addr, image.guest_size_bytes, -1);
        }
        return;
    }
    ASSERT(True(image.flags & ImageFlagBits::Registered));
    auto it = sparse_views.find(image_id);
    ASSERT(it != sparse_views.end());
    auto& sparse_maps = it->second;
    for (auto& map_view_id : sparse_maps) {
        const auto& map = slot_map_views[map_view_id];
        const DAddr cpu_addr = map.cpu_addr;
        const std::size_t size = map.size;
        device_memory.UpdatePagesCachedCount(cpu_addr, size, -1);
    }
}

template <class P>
void TextureCache<P>::DeleteImage(ImageId image_id, bool immediate_delete, FramebufferRemoval fb_removal) {
    ImageBase& image = slot_images[image_id];
    if (True(image.flags & ImageFlagBits::CollectPending)) [[unlikely]] {
        DropCollectDownloadForImage(image_id);
    }
    if (BackStats::Probes(BackStatsSelection::Group::Textures, BackStatsSelection::Level::Medium)) {
        // VM-0: the class it has when it dies, in accounted bytes.
        BackStats::Add(BackStats::shared.video_memory_deleted_bytes[static_cast<size_t>(ClassOfImage(image))],
                       AccountedImageSize(image));
    }
    if (BackStats::Enabled()) {
        // Statistics (P8): an image created later at this address starts with a first upload; who deleted this one, and
        // its shape, for the image that may be created there again.
        BackStats::Add(BackStats::shared.images_deleted, 1);
        BackStats::Add(BackStats::shared.images_deleted_by[delete_path_stats], 1);
        delete_path_stats = ResolveStats::DeleteOther;
    }
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) { // the tables of the full P8 line (3.38)
        upload_stats.Forget(image.gpu_addr);
        created_stats.Forget(image.gpu_addr);
        deleted_stats.Note(image.gpu_addr, ShapeForStats(image),
                           BackStats::shared.image_upload_interval.load(std::memory_order_relaxed));
    }
    // Statistics (V2.1, docs/speed-round.md): the time of this deletion by part, after the statistics above. Five
    // clock reads per deleted image, with the statistics on only.
    const bool time_delete = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full);
    const u64 delete_start = time_delete ? BackStats::Stamp() : 0;
    // Drop every decode still queued for it: a result left behind would be uploaded into the next
    // image to take this slot (garbage textures, or a staging overrun if that image is smaller).
    for (auto& async_decode : async_decodes) {
        if (async_decode->image_id == image_id) {
            std::scoped_lock decode_lock{async_decode->mutex};
            async_decode->cancelled = true;
        }
    }
    const u64 scaled_bytes = image.HasScaled() ? GetScaledImageSizeBytes(image) : 0;
    total_used_memory -= (std::min)(total_used_memory, scaled_bytes);
    const u64 accounted_bytes = AccountedImageSize(image);
    total_used_memory -= (std::min)(total_used_memory, accounted_bytes);
    // What the ring below holds until it frees the image, for the collector's figure (TickFrame).
    const u64 sentenced_bytes = accounted_bytes + scaled_bytes;
    const GPUVAddr gpu_addr = image.gpu_addr;
    const auto alloc_it = image_allocs_table.find(gpu_addr);
    if (alloc_it == image_allocs_table.end()) {
        ASSERT_MSG(false, "Trying to delete an image alloc that does not exist in address {:#x}",
                   gpu_addr);
        return;
    }
    const ImageAllocId alloc_id = alloc_it->second;
    std::vector<ImageId>& alloc_images = slot_image_allocs[alloc_id].images;
    const auto alloc_image_it = std::ranges::find(alloc_images, image_id);
    if (alloc_image_it == alloc_images.end()) {
        ASSERT_MSG(false, "Trying to delete an image that does not exist");
        return;
    }
    ASSERT_MSG(False(image.flags & ImageFlagBits::Tracked), "Image was not untracked");
    ASSERT_MSG(False(image.flags & ImageFlagBits::Registered), "Image was not unregistered");
    if (confirmed_gpu_images_active) [[unlikely]] {
        confirmed_gpu_images.EvictImage(image_id.Value());
    }

    // Mark render targets as dirty
    auto& dirty = maxwell3d->dirty.flags;
    DrawSplit::WriteFlag(dirty, Dirty::RenderTargets, true, DrawSides::Site::DirtyImageDeleted);
    DrawSplit::WriteFlag(dirty, Dirty::ZetaBuffer, true, DrawSides::Site::DirtyImageDeleted);
    for (size_t rt = 0; rt < NUM_RT; ++rt) {
        DrawSplit::WriteFlag(dirty, Dirty::ColorBuffer0 + rt, true, DrawSides::Site::DirtyImageDeleted);
    }
    const std::span<const ImageViewId> image_view_ids = image.image_view_ids;
    for (const ImageViewId image_view_id : image_view_ids) {
        std::ranges::replace(render_targets.color_buffer_ids, image_view_id, ImageViewId{});
        if (render_targets.depth_buffer_id == image_view_id) {
            render_targets.depth_buffer_id = ImageViewId{};
        }
    }
    const u64 references_start = time_delete ? BackStats::Stamp() : 0;
    RemoveImageViewReferences(image_view_ids);
    const u64 references_end = time_delete ? BackStats::Stamp() : 0;
    RemoveFramebuffers(image_view_ids, fb_removal);

    for (const AliasedImage& alias : image.aliased_images) {
        ImageBase& other_image = slot_images[alias.id];
        [[maybe_unused]] const size_t num_removed_aliases =
            std::erase_if(other_image.aliased_images, [image_id](const AliasedImage& other_alias) {
                return other_alias.id == image_id;
            });
        other_image.CheckAliasState();
        ASSERT_MSG(num_removed_aliases == 1, "Invalid number of removed aliases: {}",
                   num_removed_aliases);
    }
    DropOverlapLinks(image_id);
    for (const ImageViewId image_view_id : image_view_ids) {
        OnBindlessImageViewDeleted(image_view_id);
        if (!immediate_delete) {
            sentenced_image_view.Push(std::move(slot_image_views[image_view_id]));
        }
        slot_image_views.erase(image_view_id);
    }
    const bool retained = RetainPendingImageDownloads(image_id, slot_images[image_id],
                                                       uncommitted_downloads, committed_downloads);
    if (retained) {
        LOG_INFO(Render_Vulkan, "Retained image for queued download: id={}", image_id.Value());
    } else if (!immediate_delete) {
        sentenced_images.Push(std::move(slot_images[image_id]));
        sentenced_image_bytes.Push(sentenced_bytes);
    }
    slot_images.erase(image_id);

    alloc_images.erase(alloc_image_it);
    if (alloc_images.empty()) {
        image_allocs_table.erase(alloc_it);
        slot_image_allocs.erase(alloc_id);
    }
    const u64 tables_start = time_delete ? BackStats::Stamp() : 0;
    for (size_t c : active_channel_ids) {
        auto& channel_info = channel_storage[c];
#ifndef NDEBUG
        // Debug builds only, as in InvalidateScale (V2.1 of docs/speed-round.md).
        if constexpr (ENABLE_VALIDATION) {
            std::ranges::fill(channel_info.graphics_image_view_ids, CORRUPT_ID);
            std::ranges::fill(channel_info.compute_image_view_ids, CORRUPT_ID);
        }
#endif
        channel_info.graphics_image_table.Invalidate();
        channel_info.compute_image_table.Invalidate();
    }
    if (time_delete) {
        const u64 tables_end = BackStats::Stamp();
        const u64 references = references_end - references_start;
        const u64 before_tables = tables_start - delete_start;
        BackStats::Add(BackStats::shared.image_delete_ticks[0], tables_end - tables_start);
        BackStats::Add(BackStats::shared.image_delete_ticks[1], references);
        // The clock reads are not serialized: never let a reordering of a few cycles wrap the rest around.
        BackStats::Add(BackStats::shared.image_delete_ticks[2],
                       before_tables > references ? before_tables - references : 0);
        BackStats::Add(BackStats::shared.image_delete_timed, 1);
    }
    has_deleted_images = true;
    ++bank_generation; // Views erased: their ids may be reused
    ++view_generation;
}

template <class P>
void TextureCache<P>::DropOverlapLinks(ImageId image_id) {
    ImageBase& image = slot_images[image_id];
    for (const ImageId overlap_id : image.overlapping_images) {
        ImageBase& other_image = slot_images[overlap_id];
        [[maybe_unused]] const size_t num_removed_overlaps = std::erase_if(
            other_image.overlapping_images,
            [image_id](const ImageId other_overlap_id) { return other_overlap_id == image_id; });
        other_image.CheckBadOverlapState();
        ASSERT_MSG(num_removed_overlaps == 1, "Invalid number of removed overlapps: {}",
                   num_removed_overlaps);
    }
}

template <class P>
void TextureCache<P>::NoteRelocationGuard(ImageBase& image, RelocationGuard reason) {
    image.relocation_guard_noted |= reason;
    relocation_guarded_addresses[image.gpu_addr] |= reason;
    relocation_guarded_shapes[RelocationShapeKey(image.info)] |= reason;
}

template <class P>
void TextureCache<P>::CheckCrossFrameUse(ImageBase& image, bool is_modification, bool invalidate) {
    if (image.last_write_frame == ~u64{0} || invalidate || image.last_write_frame == frame_tick) {
        return;
    }
    const RelocationGuard reason = is_modification ? GuardLoaded : GuardSampled;
    if ((image.relocation_guard_noted & reason) == 0 && RelocationShaped(image.info)) {
        NoteRelocationGuard(image, reason);
    }
}

template <class P>
ImageId TextureCache<P>::RelocationCandidate(const ImageInfo& new_info, GPUVAddr gpu_addr,
                                             DAddr cpu_addr) {
    if (!RelocationShaped(new_info)) {
        return ImageId{};
    }
    const auto same_shape = [&new_info](const ImageInfo& info) {
        return RelocationShaped(info) && info.format == new_info.format &&
               info.size.width == new_info.size.width &&
               info.size.height == new_info.size.height &&
               info.size.depth == new_info.size.depth && info.block == new_info.block &&
               info.layer_stride == new_info.layer_stride &&
               info.maybe_unaligned_layer_stride == new_info.maybe_unaligned_layer_stride &&
               info.tile_width_spacing == new_info.tile_width_spacing &&
               info.native_tiling == new_info.native_tiling &&
               info.rescaleable == new_info.rescaleable &&
               info.downscaleable == new_info.downscaleable &&
               info.is_sparse == new_info.is_sparse;
    };
    ImageId old_id{};
    for (const ImageId overlap_id : join_bad_overlap_ids) {
        const ImageBase& overlap = slot_images[overlap_id];
        if (!same_shape(overlap.info) || overlap.last_write_frame == frame_tick) {
            continue;
        }
        if (!old_id || overlap.modification_tick > slot_images[old_id].modification_tick) {
            old_id = overlap_id;
        }
    }
    if (!old_id) {
        return ImageId{};
    }
    const ImageBase& old = slot_images[old_id];
    if (old.info.forced_flushed || old.info.dma_downloaded) {
        return ImageId{};
    }
    constexpr ImageFlagBits excluded =
        ImageFlagBits::Sparse | ImageFlagBits::Converted | ImageFlagBits::AsynchronousDecode |
        ImageFlagBits::IsDecoding | ImageFlagBits::Remapped | ImageFlagBits::Alias |
        ImageFlagBits::CostlyLoad | ImageFlagBits::Rescaled | ImageFlagBits::CollectPending;
    if (True(old.flags & excluded) || False(old.flags & ImageFlagBits::Registered) ||
        old.HasScaled() || !old.aliased_images.empty()) {
        return ImageId{};
    }
    const u64 distance =
        gpu_addr > old.gpu_addr ? gpu_addr - old.gpu_addr : old.gpu_addr - gpu_addr;
    constexpr DAddr StandInBase = ~(1ULL << 40);
    if (distance == 0 || distance >= old.guest_size_bytes || cpu_addr >= StandInBase ||
        old.cpu_addr >= StandInBase) {
        return ImageId{};
    }
    const auto& gpu_pages = *channel_state->gpu_page_table;
    const auto page = gpu_pages.find(old.gpu_addr >> YUZU_PAGEBITS);
    if (page == gpu_pages.end() ||
        std::ranges::find(page->second, old_id) == page->second.end()) {
        return ImageId{};
    }
    if (HasPendingImageDownload(old_id, uncommitted_downloads, committed_downloads)) {
        return ImageId{};
    }
    const auto& regs = maxwell3d->regs;
    for (u32 index = 0; index < regs.rt_control.count && index < NUM_RT; ++index) {
        const auto& rt = regs.rt[index];
        const GPUVAddr address = rt.Address();
        if (address != 0 && address != gpu_addr && rt.format != Tegra::RenderTargetFormat::NONE &&
            old.OverlapsGPU(address, 1)) {
            return ImageId{};
        }
    }
    if (regs.zeta_enable && regs.zeta.Address() != 0 && regs.zeta.Address() != gpu_addr &&
        old.OverlapsGPU(regs.zeta.Address(), 1)) {
        return ImageId{};
    }
    return old_id;
}

template <class P>
void TextureCache<P>::RelocateImage(ImageId image_id, GPUVAddr gpu_addr, DAddr cpu_addr) {
    Image& image = slot_images[image_id];
    if (True(image.flags & ImageFlagBits::Tracked)) {
        UntrackImage(image, image_id);
    }
    UnregisterImage(image_id);
    // RegisterImage below counts AccountedImageSize(image) again.
    total_used_memory -= (std::min)(total_used_memory, AccountedImageSize(image));
    DropOverlapLinks(image_id);
    image.overlapping_images.clear();
    image.CheckBadOverlapState();
    if (const auto alloc_it = image_allocs_table.find(image.gpu_addr);
        alloc_it != image_allocs_table.end()) {
        const ImageAllocId alloc_id = alloc_it->second;
        std::vector<ImageId>& alloc_images = slot_image_allocs[alloc_id].images;
        std::erase(alloc_images, image_id);
        if (alloc_images.empty()) {
            image_allocs_table.erase(alloc_it);
            slot_image_allocs.erase(alloc_id);
        }
    }
    for (const ImageViewId image_view_id : image.image_view_ids) {
        std::ranges::replace(render_targets.color_buffer_ids, image_view_id, ImageViewId{});
        if (render_targets.depth_buffer_id == image_view_id) {
            render_targets.depth_buffer_id = ImageViewId{};
        }
    }
    RemoveImageViewReferences(image.image_view_ids);
    image.gpu_addr = gpu_addr;
    image.cpu_addr = cpu_addr;
    image.cpu_addr_end = cpu_addr + image.guest_size_bytes;
    for (const ImageViewId image_view_id : image.image_view_ids) {
        slot_image_views[image_view_id].gpu_addr = gpu_addr;
    }
    image.flags &= ~(ImageFlagBits::GpuModified | ImageFlagBits::CpuModified);
    BumpBlitProofRevokeEpoch();
    image.last_write_frame = ~u64{0};
    image.relocation_guard_noted = 0;
    ArmQuietPages(image_id, image);
    TrackImage(image, image_id);
    RegisterImage(image_id);
    auto& dirty = maxwell3d->dirty.flags;
    DrawSplit::WriteFlag(dirty, Dirty::RenderTargets, true, DrawSides::Site::DirtyImageDeleted);
    DrawSplit::WriteFlag(dirty, Dirty::ZetaBuffer, true, DrawSides::Site::DirtyImageDeleted);
    for (size_t rt = 0; rt < NUM_RT; ++rt) {
        DrawSplit::WriteFlag(dirty, Dirty::ColorBuffer0 + rt, true, DrawSides::Site::DirtyImageDeleted);
    }
    for (size_t c : active_channel_ids) {
        auto& channel_info = channel_storage[c];
        channel_info.graphics_image_table.Invalidate();
        channel_info.compute_image_table.Invalidate();
    }
    ++bank_generation;
    ++view_generation;
    has_deleted_images = true;
}

template <class P>
u32 TextureCache<P>::RetireSlotPredecessors(const ImageInfo& new_info, GPUVAddr gpu_addr) {
    if (!RelocationShaped(new_info)) {
        return 0;
    }
    const auto type = VideoCore::Surface::GetFormatType(new_info.format);
    if (type != VideoCore::Surface::SurfaceType::Depth &&
        type != VideoCore::Surface::SurfaceType::Stencil &&
        type != VideoCore::Surface::SurfaceType::DepthStencil) {
        return 0;
    }
    constexpr ImageFlagBits excluded =
        ImageFlagBits::Sparse | ImageFlagBits::Converted | ImageFlagBits::AsynchronousDecode |
        ImageFlagBits::IsDecoding | ImageFlagBits::Remapped | ImageFlagBits::CostlyLoad |
        ImageFlagBits::Rescaled | ImageFlagBits::CollectPending;
    const auto bound = [this](const ImageBase& image) {
        return std::ranges::any_of(image.image_view_ids, [this](ImageViewId view) {
            return render_targets.depth_buffer_id == view ||
                   std::ranges::find(render_targets.color_buffer_ids, view) !=
                       render_targets.color_buffer_ids.end();
        });
    };
    constexpr u64 MinAgeFrames = 16;
    boost::container::small_vector<ImageId, 8> retire;
    for (const ImageId overlap_id : join_bad_overlap_ids) {
        const Image& old = slot_images[overlap_id];
        if (old.gpu_addr != gpu_addr || old.info.format != new_info.format ||
            !RelocationShaped(old.info) ||
            (old.info.size.width == new_info.size.width &&
             old.info.size.height == new_info.size.height)) {
            continue;
        }
        if (True(old.flags & excluded) || False(old.flags & ImageFlagBits::Registered) ||
            old.HasScaled() || old.last_write_frame == frame_tick ||
            frame_tick - lru_cache.Tick(old.lru_index) < MinAgeFrames) {
            continue;
        }
        const auto shape_it = relocation_guarded_shapes.find(RelocationShapeKey(old.info));
        const u8 guard = shape_it != relocation_guarded_shapes.end() ? shape_it->second : 0;
        constexpr u8 read_later = GuardSampled | GuardCpuRead;
        if (old.info.forced_flushed || old.info.dma_downloaded ||
            ((guard | old.relocation_guard_noted) & read_later) != 0) {
            continue;
        }
        if (bound(old) || HasPendingImageDownload(overlap_id, uncommitted_downloads, committed_downloads)) {
            continue;
        }
        retire.push_back(overlap_id);
    }
    for (const ImageId old_id : retire) {
        Image& old = slot_images[old_id];
        if (True(old.flags & ImageFlagBits::Tracked)) {
            UntrackImage(old, old_id);
        }
        UnregisterImage(old_id);
        DeleteImage(old_id);
    }
    if (!retire.empty()) {
        join_bad_overlap_ids.erase(
            std::remove_if(join_bad_overlap_ids.begin(), join_bad_overlap_ids.end(),
                           [&retire](ImageId id) {
                               return std::ranges::find(retire, id) != retire.end();
                           }),
            join_bad_overlap_ids.end());
        rt_churn_retired += retire.size();
    }
    return static_cast<u32>(retire.size());
}

template <class P>
void TextureCache<P>::RemoveImageViewReferences(std::span<const ImageViewId> removed_views) {
    // The entries recorded for these views, in the active channels, that still point to them: what a scan of every
    // active channel's map found (V2.1 of docs/speed-round.md; Frizti/Fritchii 3871de9d).
    image_view_descriptors.Remove(removed_views, active_channel_ids,
                                  [this](size_t c) -> auto& { return channel_storage[c].image_views; });
}

template <class P>
void TextureCache<P>::DrainPendingFramebufferRemovals() {
    pending_framebuffer_removals.Drain(
        [this] { runtime.FlushDeferredClear(); },
        [this](FramebufferId id) {
            sentenced_framebuffers.Push(std::move(slot_framebuffers[id]));
            slot_framebuffers.erase(id);
        });
}

template <class P>
void TextureCache<P>::RemoveFramebuffers(std::span<const ImageViewId> removed_views, FramebufferRemoval fb_removal) {
    const bool defer = fb_removal == FramebufferRemoval::Defer;
    if (!defer) {
        DrainPendingFramebufferRemovals();
        runtime.FlushDeferredClear();
    }
    framebuffers.EraseByDependencies(removed_views, [&](FramebufferId framebuffer_id) {
        ASSERT(framebuffer_id);
        if (framebuffer_id == last_framebuffer_id) {
            last_framebuffer_id = {};
            last_framebuffer_serial = 0;
        }
        if (defer) {
            // The object stays in its slot (the scheduler's deferred clear may point at it): see the plan's header.
            pending_framebuffer_removals.Defer(framebuffer_id);
        } else {
            sentenced_framebuffers.Push(std::move(slot_framebuffers[framebuffer_id]));
            slot_framebuffers.erase(framebuffer_id);
        }
    });
}

template <class P>
void TextureCache<P>::NoteGpuModifiedPages(ImageId image_id, const ImageBase& image) noexcept {
    if (False(image.flags & ImageFlagBits::Sparse)) {
        gpu_written_pages.Mark(image.cpu_addr, image.guest_size_bytes);
        return;
    }
    if (const auto it = sparse_views.find(image_id); it != sparse_views.end()) {
        for (const auto map_id : it->second) {
            const auto& map = slot_map_views[map_id];
            gpu_written_pages.Mark(map.cpu_addr, map.size);
        }
    }
}

template <class P>
void TextureCache<P>::MarkModification(ImageBase& image, ImageId image_id) noexcept {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcMarkModification);
    image.last_upload_hash.reset();
    image.layer_upload_hashes.clear();
    const bool was_modified = True(image.flags & ImageFlagBits::GpuModified);
    if (!was_modified && True(image.flags & ImageFlagBits::Registered)) {
        NoteGpuModifiedPages(image_id, image);
    }
    image.flags |= ImageFlagBits::GpuModified;
    image.modification_tick = ++modification_tick;
    image.last_write_frame = frame_tick;
    if (image_read_traps && !was_modified) [[unlikely]] {
        ArmImageReadTraps(image_id, image);
    }
    if (confirmed_gpu_images_active) [[unlikely]] {
        TryPublishConfirmedGpuImage(image_id, image);
    }
}

template <class P>
bool TextureCache<P>::IsSoleRegisteredImage(ImageId image_id, const ImageBase& image) const noexcept {
    if (gpu_memory == nullptr || channel_state == nullptr || channel_state->gpu_page_table == nullptr) {
        return false;
    }
    if (image.cpu_addr == 0 || image.guest_size_bytes == 0 || image.gpu_addr == 0 ||
        image.cpu_addr >= ~(u64{1} << 40)) {
        return false;
    }
    if (!True(image.flags & ImageFlagBits::Registered) || !True(image.flags & ImageFlagBits::GpuModified) ||
        True(image.flags & (ImageFlagBits::Sparse | ImageFlagBits::Remapped |
                            ImageFlagBits::BadOverlap))) {
        return false;
    }
    const auto& info = image.info;
    if (info.num_samples != 1 || info.resources.levels != 1 || info.resources.layers != 1 ||
        info.tile_width_spacing != 0 || info.size.depth != 1 || info.block.depth != 0 ||
        (info.type != ImageType::e2D && info.type != ImageType::Linear)) {
        return false;
    }
    const u64 cpu_first = image.cpu_addr >> YUZU_PAGEBITS;
    const u64 cpu_last = (image.cpu_addr + image.guest_size_bytes - 1) >> YUZU_PAGEBITS;
    for (u64 page = cpu_first; page <= cpu_last; ++page) {
        const auto it = page_table.find(page);
        if (it == page_table.end()) {
            continue;
        }
        for (const ImageMapId map_id : it->second) {
            const ImageMapView& map = slot_map_views[map_id];
            if (map.image_id == image_id) {
                continue;
            }
            if (True(slot_images[map.image_id].flags & ImageFlagBits::Registered) &&
                map.Overlaps(image.cpu_addr, image.guest_size_bytes)) {
                return false;
            }
        }
    }
    const u64 gpu_first = image.gpu_addr >> YUZU_PAGEBITS;
    const u64 gpu_last = (image.gpu_addr + image.guest_size_bytes - 1) >> YUZU_PAGEBITS;
    const auto& gpu_table = *channel_state->gpu_page_table;
    for (u64 page = gpu_first; page <= gpu_last; ++page) {
        const auto it = gpu_table.find(page);
        if (it == gpu_table.end()) {
            continue;
        }
        for (const ImageId other_id : it->second) {
            if (other_id == image_id) {
                continue;
            }
            const ImageBase& other = slot_images[other_id];
            if (True(other.flags & ImageFlagBits::Registered) &&
                other.OverlapsGPU(image.gpu_addr, image.guest_size_bytes)) {
                return false;
            }
        }
    }
    return true;
}

template <class P>
void TextureCache<P>::TryPublishConfirmedGpuImage(ImageId image_id, const ImageBase& image) noexcept {
    if (gpu_memory == nullptr || image.cpu_addr == 0 || image.guest_size_bytes == 0 || image.gpu_addr == 0 ||
        image.cpu_addr >= ~(u64{1} << 40) ||
        !True(image.flags & ImageFlagBits::Registered) || !True(image.flags & ImageFlagBits::GpuModified) ||
        True(image.flags & (ImageFlagBits::Sparse | ImageFlagBits::Remapped |
                            ImageFlagBits::BadOverlap)) ||
        image.info.num_samples != 1 || image.info.resources.levels != 1 || image.info.resources.layers != 1 ||
        image.info.tile_width_spacing != 0 || image.info.size.depth != 1 || image.info.block.depth != 0 ||
        (image.info.type != ImageType::e2D && image.info.type != ImageType::Linear)) {
        confirmed_gpu_images.EvictImage(image_id.Value());
        return;
    }
    const u64 map_gen = gpu_memory->CommandMapGeneration();
    if (!VideoCommon::RenderPages::GuardStable(map_gen, map_gen)) {
        confirmed_gpu_images.EvictImage(image_id.Value());
        return;
    }
    const u64 as_id = gpu_memory->GetID();
    const u64 packet = VideoCommon::RenderPages::playing_packet;
    if (confirmed_gpu_images.TryRefreshLive(image_id.Value(), as_id, map_gen, packet, image.modification_tick)) {
        return;
    }
    if (!IsSoleRegisteredImage(image_id, image)) {
        confirmed_gpu_images.EvictImage(image_id.Value());
        return;
    }
    const VideoCore::Surface::PixelFormat format = image.info.format;
    ConfirmedGpuImages::ConfirmedEntry entry;
    entry.image_id = image_id.Value();
    entry.cpu_addr = image.cpu_addr;
    entry.size = image.guest_size_bytes;
    entry.gpu_addr = image.gpu_addr;
    entry.as_id = as_id;
    entry.map_gen = map_gen;
    entry.modification_tick = image.modification_tick;
    entry.confirmed_packet = packet;
    entry.surface.format = static_cast<std::uint32_t>(format);
    entry.surface.bytes_per_block = VideoCore::Surface::BytesPerBlock(format);
    entry.surface.is_color =
        VideoCore::Surface::GetFormatType(format) == VideoCore::Surface::SurfaceType::ColorTexture;
    entry.surface.kind = image.info.type == ImageType::e2D
                             ? ConfirmedGpuImages::SurfaceKind::BlockLinear2D
                             : ConfirmedGpuImages::SurfaceKind::Linear;
    entry.surface.width = image.info.size.width;
    entry.surface.height = image.info.size.height;
    entry.surface.pitch = image.info.pitch;
    entry.surface.block_width = image.info.block.width;
    entry.surface.block_height = image.info.block.height;
    entry.surface.block_depth = image.info.block.depth;
    confirmed_gpu_images.Publish(entry);
}

template <class P>
bool TextureCache<P>::ImageReadTraps() {
    namespace RT = Core::Memory::ReadTraps;
    const auto& session = Core::Policy::Session();
    const bool vulkan =
        !P::IS_OPENGL && (Settings::values.renderer_backend.GetValue() == Settings::RendererBackend::Vulkan);
    const bool read_traps =
        Core::Policy::NativeReadBackTraps(Core::Policy::NativeReadBackOnBackend(session.native_read_back, vulkan));
    const auto effective = RT::DecideProtection(
        static_cast<RT::Protection>(session.guest_read_protection), read_traps,
        Settings::values.use_reactive_flushing.GetValue(), vulkan, Settings::IsFastmemEnabled(),
        Settings::values.cpu_backend.GetValue() == Settings::CpuBackend::Nce);
    return effective.mode == RT::Protection::Verify || effective.mode == RT::Protection::Owner;
}

template <class P>
void TextureCache<P>::ArmImageReadTraps(ImageId image_id, ImageBase& image) {
    if (BackStats::Probes(BackStatsSelection::Group::Storage, BackStatsSelection::Level::Medium)) {
        BackStats::Add(BackStats::shared.grp_image_transitions, 1);
    }
    using Core::Memory::ReadTraps::Owner;
    if (False(image.flags & ImageFlagBits::Sparse)) {
        if (image.cpu_addr < ~(1ULL << 40)) {
            device_memory.ArmReadTraps(image.cpu_addr, image.guest_size_bytes, Owner::Image);
        }
        return;
    }
    if (True(image.flags & ImageFlagBits::Registered)) {
        if (const auto it = sparse_views.find(image_id); it != sparse_views.end()) {
            for (const auto& map_view_id : it->second) {
                const auto& map = slot_map_views[map_view_id];
                device_memory.ArmReadTraps(map.cpu_addr, map.size, Owner::Image);
            }
            return;
        }
    }
    ForEachSparseSegment(image, [this]([[maybe_unused]] GPUVAddr gpu_addr, DAddr cpu_addr, size_t size) {
        device_memory.ArmReadTraps(cpu_addr, size, Owner::Image);
    });
}

template <class P>
void TextureCache<P>::SynchronizeAliases(ImageId image_id) {
    boost::container::small_vector<const AliasedImage*, 8> aliased_images;
    Image& image = slot_images[image_id];
    bool any_rescaled = True(image.flags & ImageFlagBits::Rescaled);
    bool any_modified = True(image.flags & ImageFlagBits::GpuModified);
    u64 most_recent_tick = image.modification_tick;
    for (const AliasedImage& aliased : image.aliased_images) {
        ImageBase& aliased_image = slot_images[aliased.id];
        if (image.modification_tick < aliased_image.modification_tick) {
            most_recent_tick = (std::max)(most_recent_tick, aliased_image.modification_tick);
            aliased_images.push_back(&aliased);
            any_rescaled |= True(aliased_image.flags & ImageFlagBits::Rescaled);
            any_modified |= True(aliased_image.flags & ImageFlagBits::GpuModified);
        }
    }
    if (aliased_images.empty()) {
        return;
    }
    // Statistics (P8): from here on there is an alias to copy from.
    const ResolveStats::Scope scope{ResolveStats::Aliases};
    const bool can_rescale = ImageCanRescale(image);
    if (any_rescaled) {
        if (can_rescale) {
            ScaleUp(image);
        } else {
            ScaleDown(image);
        }
    }
    image.modification_tick = most_recent_tick;
    if (any_modified) {
        const bool was_modified = True(image.flags & ImageFlagBits::GpuModified);
        if (!was_modified && True(image.flags & ImageFlagBits::Registered)) {
            NoteGpuModifiedPages(image_id, image);
        }
        image.flags |= ImageFlagBits::GpuModified;
        if (image_read_traps && !was_modified) [[unlikely]] {
            ArmImageReadTraps(image_id, image); // docs/critical-path-study.md 10.164: the alias propagation
        }
        if (confirmed_gpu_images_active) [[unlikely]] {
            TryPublishConfirmedGpuImage(image_id, image);
        }
    }
    std::ranges::sort(aliased_images, [this](const AliasedImage* lhs, const AliasedImage* rhs) {
        const ImageBase& lhs_image = slot_images[lhs->id];
        const ImageBase& rhs_image = slot_images[rhs->id];
        return lhs_image.modification_tick < rhs_image.modification_tick;
    });
    const auto& resolution = Settings::values.resolution_info;
    for (const AliasedImage* const aliased : aliased_images) {
        if (!resolution.active || !any_rescaled) {
            CopyImage(image_id, aliased->id, aliased->copies);
            continue;
        }
        Image& aliased_image = slot_images[aliased->id];
        if (!can_rescale) {
            ScaleDown(aliased_image);
            CopyImage(image_id, aliased->id, aliased->copies);
            continue;
        }
        ScaleUp(aliased_image);
        CopyImage(image_id, aliased->id, aliased->copies);
    }
}

template <class P>
void TextureCache<P>::PrepareImage(ImageId image_id, bool is_modification, bool invalidate) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcPrepareImage);
    Image& image = slot_images[image_id];
    CheckCrossFrameUse(image, is_modification, invalidate);
    if (invalidate) {
        image.dirty_layers.clear();
        image.last_upload_hash.reset();
        image.layer_upload_hashes.clear();
        if (True(image.flags & ImageFlagBits::CpuModified)) {
            ArmQuietPages(image_id, image); // docs/draw-path-plan.md 20.1, as in RefreshContents
        }
        // GR-D1: when invalidate && is_modification, MarkModification sets GpuModified right below.
        // Keeping GpuModified across the invalidate avoids re-arming read traps (and re-marking
        // gpu_written_pages) on already-GPU-modified render targets on every full clear/overwrite.
        // If the image was untracked, TrackImage below still re-arms read traps when GpuModified is set.
        if (is_modification) {
            image.flags &= ~ImageFlagBits::CpuModified;
        } else {
            image.flags &= ~(ImageFlagBits::CpuModified | ImageFlagBits::GpuModified);
            BumpBlitProofRevokeEpoch();
        }
        if (confirmed_gpu_images_active && !is_modification) [[unlikely]] {
            confirmed_gpu_images.EvictImage(image_id.Value());
        }
        if (False(image.flags & ImageFlagBits::Tracked)) {
            TrackImage(image, image_id);
        }
    } else {
        RefreshContents(image, image_id);
        if (!image.aliased_images.empty()) {
            SynchronizeAliases(image_id);
        }
    }
    if (is_modification) {
        MarkModification(image, image_id);
    }
    if (image.lru_touched_tick != frame_tick) {
        image.lru_touched_tick = frame_tick;
        lru_cache.Touch(image.lru_index, frame_tick);
    }
}

template <class P>
void TextureCache<P>::PrepareImageView(ImageViewId image_view_id, bool is_modification,
                                       bool invalidate) {
    if (!image_view_id) {
        return;
    }
    const ImageViewBase& image_view = slot_image_views[image_view_id];
    if (image_view.IsBuffer()) {
        return;
    }
    PrepareImage(image_view.image_id, is_modification, invalidate);
}

template <class P>
template <typename Table>
bool TextureCache<P>::BankTableMatches(const TextureBankKey& entry, const Table& table) const {
    return entry.channel == channel_state && entry.table_addr == table.current_gpu_addr &&
           entry.table_limit == table.current_limit && entry.snapshot.Matches(*gpu_memory);
}

template <class P>
template <typename Table>
bool TextureCache<P>::CaptureBank(TextureBankKey& entry, u64 hash, std::span<const u32> indices,
                                  const Table& table) {
    using Descriptor = typename std::remove_cvref_t<decltype(table.descriptors)>::value_type;
    entry.stamp = 0;
    entry.hash = hash;
    entry.indices.assign(indices.begin(), indices.end());
    entry.channel = channel_state;
    entry.table_addr = table.current_gpu_addr;
    entry.table_limit = table.current_limit;
    if (!entry.snapshot.Capture(*gpu_memory, table.current_gpu_addr, indices, table.current_limit,
                                sizeof(Descriptor))) {
        return false;
    }
    // The ids were resolved from the table's copies of the entries (DescriptorTable::Read); the
    // snapshot is only valid if memory still holds those.
    for (const u32 index : indices) {
        if (index > table.current_limit) {
            continue;
        }
        const u8* const captured = entry.snapshot.Entry(index);
        if (!captured || !table.IsRead(index) || index >= table.descriptors.size() ||
            std::memcmp(captured, &table.descriptors[index], sizeof(Descriptor)) != 0) {
            entry.snapshot.Clear();
            return false;
        }
    }
    return true;
}

template <class P>
u64 TextureCache<P>::TryReuseViewBank(u64 hash, std::span<const u32> tics,
                                      std::span<ImageViewId> ids) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcViewBank);
    auto& stats = CompactTextureStats::Get();
    ViewBankEntry* const entry = view_banks.Find(hash, tics);
    if (!entry || entry->ids.size() != ids.size()) {
        ++stats.view_misses;
        return 0;
    }
    const auto& table = channel_state->graphics_image_table;
    if (entry->channel != channel_state || entry->table_addr != table.current_gpu_addr ||
        entry->table_limit != table.current_limit) {
        ++stats.view_stale_table;
        return 0;
    }
    if (entry->generation != bank_generation) {
        ++stats.view_stale_generation;
        return 0;
    }
    if (!entry->snapshot.Matches(*gpu_memory)) {
        ++stats.view_stale_memory;
        return 0;
    }
    // What preparing every view would still have done: keep the images recent for the garbage
    // collector (once per frame is what it looks at) and synchronize aliased images.
    if (entry->frame_tick != frame_tick) {
        for (const ImageId image_id : entry->images) {
            lru_cache.Touch(slot_images[image_id].lru_index, frame_tick);
        }
        entry->frame_tick = frame_tick;
    }
    for (const ImageId image_id : entry->alias_images) {
        PrepareImage(image_id, false, false);
        if (entry->generation != bank_generation) {
            break;
        }
    }
    stats.alias_prepares += entry->alias_images.size();
    if (entry->generation != bank_generation) {
        // The synchronization rescaled an image (its views were recreated)
        ++stats.view_stale_generation;
        return 0;
    }
    std::ranges::copy(entry->ids, ids.begin());
    view_banks.Touch(*entry);
    ++stats.view_hits;
    stats.snapshot_bytes += entry->snapshot.Bytes();
    return entry->stamp;
}

template <class P>
u64 TextureCache<P>::StoreViewBank(u64 hash, std::span<const u32> tics,
                                   std::span<const ImageViewId> ids) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcViewBank);
    if (tics.empty() || tics.size() != ids.size()) {
        return 0;
    }
    auto& stats = CompactTextureStats::Get();
    const auto& table = channel_state->graphics_image_table;
    ViewBankEntry& entry = view_banks.Slot(hash, tics);
    // The same bank resolved the same way (another stage of this draw): keep its stamp.
    if (entry.SameIndices(hash, tics) && entry.generation == bank_generation &&
        std::ranges::equal(entry.ids, ids) && BankTableMatches(entry, table)) {
        view_banks.Touch(entry);
        return entry.stamp;
    }
    entry.stamp = 0;
    entry.images.clear();
    entry.alias_images.clear();
    for (const ImageViewId id : ids) {
        if (!id || id == NULL_IMAGE_VIEW_ID) {
            continue;
        }
        const ImageViewBase& view = slot_image_views[id];
        if (view.IsBuffer() || !view.image_id) {
            continue;
        }
        entry.images.push_back(view.image_id);
    }
    std::ranges::sort(entry.images);
    const auto unique_end = std::ranges::unique(entry.images);
    entry.images.erase(unique_end.begin(), unique_end.end());
    for (const ImageId image_id : entry.images) {
        const Image& image = slot_images[image_id];
        if (True(image.flags & ImageFlagBits::CpuModified)) {
            // Its upload is still pending (preparation did not run or was undone); a reuse would
            // skip it.
            ++stats.view_unstored;
            return 0;
        }
        if (!image.aliased_images.empty()) {
            entry.alias_images.push_back(image_id);
        }
    }
    if (!CaptureBank(entry, hash, tics, table)) {
        ++stats.view_unstored;
        return 0;
    }
    entry.ids.assign(ids.begin(), ids.end());
    entry.generation = bank_generation;
    entry.frame_tick = frame_tick;
    entry.stamp = ++bank_stamp;
    view_banks.Touch(entry);
    return entry.stamp;
}

template <class P>
u64 TextureCache<P>::TryReuseSamplerBank(u64 hash, std::span<const u32> tscs,
                                         std::span<SamplerId> ids) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcSamplerBank);
    auto& stats = CompactTextureStats::Get();
    SamplerBankEntry* const entry = sampler_banks.Find(hash, tscs);
    // Samplers are never deleted: the ids only depend on the table and its entries.
    if (!entry || entry->ids.size() != ids.size() ||
        !BankTableMatches(*entry, channel_state->graphics_sampler_table)) {
        ++stats.sampler_misses;
        return 0;
    }
    std::ranges::copy(entry->ids, ids.begin());
    sampler_banks.Touch(*entry);
    ++stats.sampler_hits;
    return entry->stamp;
}

template <class P>
u64 TextureCache<P>::StoreSamplerBank(u64 hash, std::span<const u32> tscs,
                                      std::span<const SamplerId> ids) {
    DrawSides::TextureCacheEntry(DrawSides::Site::TcSamplerBank);
    if (tscs.empty() || tscs.size() != ids.size()) {
        return 0;
    }
    const auto& table = channel_state->graphics_sampler_table;
    SamplerBankEntry& entry = sampler_banks.Slot(hash, tscs);
    if (entry.SameIndices(hash, tscs) && std::ranges::equal(entry.ids, ids) &&
        BankTableMatches(entry, table)) {
        sampler_banks.Touch(entry);
        return entry.stamp;
    }
    if (!CaptureBank(entry, hash, tscs, table)) {
        return 0;
    }
    entry.ids.assign(ids.begin(), ids.end());
    entry.stamp = ++bank_stamp;
    sampler_banks.Touch(entry);
    return entry.stamp;
}

template <class P>
void TextureCache<P>::CopyImage(ImageId dst_id, ImageId src_id, std::vector<ImageCopy> copies) {
    Image& dst = slot_images[dst_id];
    Image& src = slot_images[src_id];
    dst.last_upload_hash.reset();
    dst.layer_upload_hashes.clear();
    const bool is_rescaled = True(src.flags & ImageFlagBits::Rescaled);
    if (is_rescaled) {
        ASSERT(True(dst.flags & ImageFlagBits::Rescaled));
        const bool both_2d{src.info.type == ImageType::e2D && dst.info.type == ImageType::e2D};
        const auto& resolution = Settings::values.resolution_info;
        for (auto& copy : copies) {
            copy.src_offset.x = resolution.ScaleUp(copy.src_offset.x);
            copy.dst_offset.x = resolution.ScaleUp(copy.dst_offset.x);
            copy.extent.width = resolution.ScaleUp(copy.extent.width);
            if (both_2d) {
                copy.src_offset.y = resolution.ScaleUp(copy.src_offset.y);
                copy.dst_offset.y = resolution.ScaleUp(copy.dst_offset.y);
                copy.extent.height = resolution.ScaleUp(copy.extent.height);
            }
        }
    }
    const auto dst_format_type = GetFormatType(dst.info.format);
    const auto src_format_type = GetFormatType(src.info.format);
    if (src_format_type == dst_format_type) {
        if constexpr (HAS_EMULATED_COPIES) {
            if (!runtime.CanImageBeCopied(dst, src)) {
                return runtime.EmulateCopyImage(dst, src, copies);
            }
        }
        return runtime.CopyImage(dst, src, copies);
    }
    UNIMPLEMENTED_IF(dst.info.type != ImageType::e2D);
    UNIMPLEMENTED_IF(src.info.type != ImageType::e2D);
    if (runtime.ShouldReinterpret(dst, src)) {
        return runtime.ReinterpretImage(dst, src, copies);
    }
    for (const ImageCopy& copy : copies) {
        UNIMPLEMENTED_IF(copy.dst_subresource.num_layers != 1);
        UNIMPLEMENTED_IF(copy.src_subresource.num_layers != 1);
        UNIMPLEMENTED_IF(copy.src_offset != Offset3D{});
        UNIMPLEMENTED_IF(copy.dst_offset != Offset3D{});

        const SubresourceBase dst_base{
            .level = copy.dst_subresource.base_level,
            .layer = copy.dst_subresource.base_layer,
        };
        const SubresourceBase src_base{
            .level = copy.src_subresource.base_level,
            .layer = copy.src_subresource.base_layer,
        };
        const SubresourceExtent dst_extent{.levels = 1, .layers = 1};
        const SubresourceExtent src_extent{.levels = 1, .layers = 1};
        const SubresourceRange dst_range{.base = dst_base, .extent = dst_extent};
        const SubresourceRange src_range{.base = src_base, .extent = src_extent};
        // A 4-byte colour image aliased with an X8_D24 one is read and written through A8B8G8R8_UNORM views, the
        // layout the X8D24 converters use (depth_color_conversion.h; Frizti/Fritchii fritchii-v5.8.4 4f5c531,
        // TextureCache::CopyImage and GetAliasConversionFormat).
        PixelFormat dst_format = AliasConversionFormat(dst.info.format, src.info.format);
        const PixelFormat src_format = AliasConversionFormat(src.info.format, dst.info.format);
        if (GetFormatType(src.info.format) == SurfaceType::DepthStencil &&
            GetFormatType(dst_format) == SurfaceType::ColorTexture &&
            BytesPerBlock(dst_format) == 4) {
            dst_format = PixelFormat::A8B8G8R8_UNORM;
        }
        const ImageViewInfo dst_view_info(ImageViewType::e2D, dst_format, dst_range);
        const ImageViewInfo src_view_info(ImageViewType::e2D, src_format, src_range);
        const auto [dst_framebuffer_id, dst_view_id] = RenderTargetFromImage(dst_id, dst_view_info);
        Framebuffer* const dst_framebuffer = &slot_framebuffers[dst_framebuffer_id];
        const ImageViewId src_view_id = FindOrEmplaceImageView(src_id, src_view_info);
        ImageView& dst_view = slot_image_views[dst_view_id];
        ImageView& src_view = slot_image_views[src_view_id];
        [[maybe_unused]] const Extent3D expected_size{
            .width = (std::min)(dst_view.size.width, src_view.size.width),
            .height = (std::min)(dst_view.size.height, src_view.size.height),
            .depth = (std::min)(dst_view.size.depth, src_view.size.depth),
        };
        const Extent3D scaled_extent = [is_rescaled, expected_size]() {
            if (!is_rescaled) {
                return expected_size;
            }
            const auto& resolution = Settings::values.resolution_info;
            return Extent3D{
                .width = resolution.ScaleUp(expected_size.width),
                .height = resolution.ScaleUp(expected_size.height),
                .depth = expected_size.depth,
            };
        }();
        UNIMPLEMENTED_IF(copy.extent != scaled_extent);

        runtime.ConvertImage(dst_framebuffer, dst_view, src_view);
    }
}

template <class P>
void TextureCache<P>::BindRenderTarget(ImageViewId* old_id, ImageViewId new_id) {
    if (*old_id == new_id) {
        return;
    }
    if (new_id) {
        const ImageViewBase& old_view = slot_image_views[new_id];
        if (True(old_view.flags & ImageViewFlagBits::PreemtiveDownload)) {
            const PendingDownload new_download{true, 0, old_view.image_id};
            uncommitted_downloads.emplace_back(new_download);
            has_uncommitted_downloads.store(true, std::memory_order_release);
            VideoCommon::LotCensus::NoteAdd(VideoCommon::LotCensus::Lot::Texture); // EDEN_LOT_CENSUS (SB1)
        }
    }
    *old_id = new_id;
}

template <class P>
std::pair<FramebufferId, ImageViewId> TextureCache<P>::RenderTargetFromImage(
    ImageId image_id, const ImageViewInfo& view_info) {
    const ImageViewId view_id = FindOrEmplaceImageView(image_id, view_info);
    const ImageBase& image = slot_images[image_id];
    const bool is_rescaled = True(image.flags & ImageFlagBits::Rescaled);
    const bool is_color = GetFormatType(image.info.format) == SurfaceType::ColorTexture;
    const ImageViewId color_view_id = is_color ? view_id : ImageViewId{};
    const ImageViewId depth_view_id = is_color ? ImageViewId{} : view_id;
    Extent3D extent = MipSize(image.info.size, view_info.range.base.level);
    if (is_rescaled) {
        const auto& resolution = Settings::values.resolution_info;
        extent.width = resolution.ScaleUp(extent.width);
        if (image.info.type == ImageType::e2D) {
            extent.height = resolution.ScaleUp(extent.height);
        }
    }
    const u32 num_samples = image.info.num_samples;
    const auto [samples_x, samples_y] = SamplesLog2(num_samples);
    const FramebufferId framebuffer_id = GetFramebufferId(RenderTargets{
        .color_buffer_ids = {color_view_id},
        .depth_buffer_id = depth_view_id,
        .size = {extent.width >> samples_x, extent.height >> samples_y},
        .is_rescaled = is_rescaled,
    });
    return {framebuffer_id, view_id};
}

template <class P>
ClearCover::Area TextureCache<P>::ClearCoverArea() const {
    // What UpdateRenderTargets is about to bind: the clip it gives the framebuffer as its size, and every target the
    // registers enable (FindColorBuffer and FindDepthBuffer decide the same way). A backend clears no further than
    // the smallest of them.
    const auto& regs = maxwell3d->regs;
    u32 width = regs.surface_clip.width;
    u32 height = regs.surface_clip.height;
    const auto bound = [&width, &height](const ImageInfo& info) {
        if (info.type == ImageType::Linear) {
            // An existing pitch-linear image is matched with its size rounded (FindImage, IsPitchLinearSameSize):
            // the bound image may be smaller than the registers say.
            return false;
        }
        width = (std::min)(width, info.size.width);
        height = (std::min)(height, info.size.height);
        return true;
    };
    for (size_t index = 0; index < NUM_RT && index < regs.rt_control.count; ++index) {
        const auto& rt = regs.rt[index];
        if (rt.Address() == 0 || rt.format == Tegra::RenderTargetFormat::NONE) {
            continue;
        }
        if (!bound(ImageInfo(rt, regs.anti_alias_samples_mode))) {
            return {};
        }
    }
    if (regs.zeta_enable && regs.zeta.Address() != 0 &&
        !bound(ImageInfo(regs.zeta, regs.zeta_size, regs.anti_alias_samples_mode))) {
        return {};
    }
    // With the targets rescaled the backend clears a scaled area; one that rounds to nothing is no clear at all.
    const auto& resolution = Settings::values.resolution_info;
    if (((u64{width} * resolution.up_scale) >> resolution.down_shift) == 0 ||
        ((u64{height} * resolution.up_scale) >> resolution.down_shift) == 0) {
        return {};
    }
    return {width, height};
}

template <class P>
bool TextureCache<P>::JoinHasWholeAliasCopy(const Image& new_image) const {
    // P-2a: the inputs of AliasCover::WritesWholeImage for every alias copy in join_copies_to_do, with the same
    // conditions the copy loop of JoinImages tests (IsSafeGpuCopy, the sample count, an entry in join_alias_indices;
    // AliasCover::IsCopied). Reads only the join's own state; no guest memory.
    if (std::ranges::none_of(join_copies_to_do, &JoinCopy::is_alias)) {
        return false;
    }
    const ImageInfo& info = new_image.info;
    const AliasCover::ImageFacts target_facts{
        .type_2d = info.type == ImageType::e2D,
        .format = static_cast<u32>(info.format),
        .samples = info.num_samples,
        .sparse = True(new_image.flags & ImageFlagBits::Sparse),
    };
    const u32 block_width = VideoCore::Surface::DefaultBlockWidth(info.format);
    const u32 block_height = VideoCore::Surface::DefaultBlockHeight(info.format);
    boost::container::small_vector<AliasCover::LevelBlocks, 16> levels;
    for (s32 level = 0; level < info.resources.levels; ++level) {
        const Extent3D size = MipSize(info.size, static_cast<u32>(level));
        levels.push_back({Common::DivCeil(size.width, block_width), Common::DivCeil(size.height, block_height)});
    }
    boost::container::small_vector<AliasCover::AliasCopy, 8> aliases;
    for (const JoinCopy& copy : join_copies_to_do) {
        if (!copy.is_alias) {
            continue;
        }
        const ImageBase& overlap = slot_images[copy.id];
        const auto index = join_alias_indices.find(copy.id);
        const bool has_copies = index != join_alias_indices.end();
        aliases.push_back(AliasCover::AliasCopy{
            .alias =
                {
                    .image = {.type_2d = overlap.info.type == ImageType::e2D,
                              .format = static_cast<u32>(overlap.info.format),
                              .samples = overlap.info.num_samples,
                              .sparse = True(overlap.flags & ImageFlagBits::Sparse)},
                    .gpu_modified = True(overlap.flags & ImageFlagBits::GpuModified),
                    .cpu_modified = True(overlap.flags & ImageFlagBits::CpuModified),
                    .safe_gpu_copy = overlap.IsSafeGpuCopy(),
                    .has_copies = has_copies,
                },
            .copies = has_copies ? std::span<const ImageCopy>(new_image.aliased_images[index->second].copies)
                                 : std::span<const ImageCopy>{},
        });
    }
    return AliasCover::AnyWritesWholeImage(aliases, target_facts, levels, info.resources.layers);
}

template <class P>
bool TextureCache<P>::JoinHasWholeOverlapCopy(const Image& new_image) const {
    const size_t slice_count = WholeImageSliceCount(new_image.info);
    if (slice_count == 0) {
        return false;
    }
    bool any_gpu_overlap = false;
    for (const JoinCopy& copy : join_copies_to_do) {
        if (!copy.is_alias && True(slot_images[copy.id].flags & ImageFlagBits::GpuModified) &&
            slot_images[copy.id].info.num_samples == 1) {
            any_gpu_overlap = true;
            break;
        }
    }
    if (!any_gpu_overlap) {
        return false;
    }
    boost::container::small_vector<u8, 64> written(slice_count, u8{0});
    for (const JoinCopy& copy : join_copies_to_do) {
        if (copy.is_alias) {
            continue;
        }
        const Image& overlap = slot_images[copy.id];
        if (False(overlap.flags & ImageFlagBits::GpuModified) || overlap.info.num_samples != 1) {
            continue;
        }
        const auto base = new_image.TryFindBase(overlap.gpu_addr);
        if (!base) {
            continue;
        }
        MarkSubresourcesWrittenWhole(
            new_image, overlap, MakeShrinkImageCopies(new_image.info, overlap.info, *base, 1, 0),
            written);
    }
    return std::ranges::all_of(written, [](u8 whole) { return whole != 0; });
}

template <class P>
void TextureCache<P>::NoteJoinForStats(const Image& new_image, const RenderTargetRequest* target,
                                       AliasCover::Upload upload, bool whole_alias_copy) {
    // D1 (docs/ocarina-walk-design.md 9.2), statistics only, under the cache lock JoinImages holds: why a new image of
    // 1 MiB or more was uploaded from guest memory or not (the covering clear; P-2a, a whole alias copy), and whether
    // one alias copy writes it whole. Called after the aliases have their copies and before the copy loop runs; it
    // reads no guest memory. Nothing here changes what is uploaded or copied.
    auto& shared = BackStats::shared;
    const u64 bytes = new_image.guest_size_bytes;
    const size_t path = target ? (target->clear ? 0 : 2) : (create_path_stats == ResolveStats::CreatedSampled ? 1 : 2);
    const bool uploaded = upload == AliasCover::Upload::Guest;
    // "Not uploaded" keeps its meaning (the covering clear); the alias-copy skips have their own counters.
    if (upload == AliasCover::Upload::SkippedWholeAliasCopy) {
        BackStats::Add(shared.join_alias_skipped_n[path], 1);
        BackStats::Add(shared.join_alias_skipped_bytes[path], bytes);
    } else {
        BackStats::Add(uploaded ? shared.join_uploaded_n[path] : shared.join_skipped_n[path], 1);
        BackStats::Add(uploaded ? shared.join_uploaded_bytes[path] : shared.join_skipped_bytes[path], bytes);
    }
    if (target && target->clear && uploaded) {
        const auto type = VideoCore::Surface::GetFormatType(new_image.info.format);
        const size_t kind = type == VideoCore::Surface::SurfaceType::Depth ? 1
                            : type == VideoCore::Surface::SurfaceType::ColorTexture ? 0
                                                                                    : 2;
        // IsCreatedByCoveringClear just named the reason: a verdict other than Covers, or Count (receives contents).
        const size_t reason = join_clear_reason_stats == static_cast<size_t>(ClearCover::Verdict::Count)
                                  ? 3
                                  : join_clear_reason_stats - 1;
        if (reason < 4) {
            BackStats::Add(shared.join_clear_uncovered[reason * 3 + kind], 1);
        }
    }
    if (uploaded && !join_copies_to_do.empty()) {
        BackStats::Add(shared.join_with_copy_n, 1);
        BackStats::Add(shared.join_with_copy_bytes, bytes);
        // Since P-2a an upload with a whole alias copy is only the deferred one (asynchronous decode).
        if (whole_alias_copy) {
            BackStats::Add(shared.join_whole_copy_n, 1);
            BackStats::Add(shared.join_whole_copy_bytes, bytes);
        }
    }
    // The address recreated most in the interval, and the sizes it was created with.
    const u64 interval = shared.image_upload_interval.load(std::memory_order_relaxed);
    const auto top = recreated_sizes_stats.Note(interval, new_image.gpu_addr, new_image.info.size.width,
                                                new_image.info.size.height);
    shared.join_top_interval.store(interval, std::memory_order_relaxed);
    shared.join_top_address.store(top.address, std::memory_order_relaxed);
    shared.join_top_created.store(top.created, std::memory_order_relaxed);
    shared.join_top_distinct.store(top.distinct, std::memory_order_relaxed);
    shared.join_top_min_side.store(top.min_side, std::memory_order_relaxed);
    shared.join_top_max_side.store(top.max_side, std::memory_order_relaxed);
    shared.join_top_non_square.store(top.non_square, std::memory_order_relaxed);
    shared.join_top_saturated.store(top.saturated ? 1 : 0, std::memory_order_relaxed);
}

template <class P>
bool TextureCache<P>::IsCreatedByCoveringClear(const RenderTargetRequest* target,
                                               const ImageBase& image, bool receives_contents) {
    if (!target) {
        return false;
    }
    const bool stats = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full); // the full P8 line (3.38)
    if (!target->clear) {
        if (stats) {
            BackStats::Add(BackStats::shared.render_targets_created_outside_clear, 1);
        }
        return false;
    }
    const ImageInfo& info = image.info;
    const auto type = VideoCore::Surface::GetFormatType(info.format);
    const ClearCover::Target facts{
        .is_depth_stencil = target->is_depth_stencil,
        .color_index = target->color_index,
        .has_depth = type == VideoCore::Surface::SurfaceType::Depth ||
                     type == VideoCore::Surface::SurfaceType::DepthStencil,
        .has_stencil = type == VideoCore::Surface::SurfaceType::Stencil ||
                       type == VideoCore::Surface::SurfaceType::DepthStencil,
        .width = info.size.width,
        .height = info.size.height,
        .depth = info.size.depth,
        .levels = static_cast<u32>(info.resources.levels),
        .layers = static_cast<u32>(info.resources.layers),
        .samples = info.num_samples,
    };
    ClearCover::Verdict verdict = ClearCover::Evaluate(*target->clear, ClearCoverArea(), facts);
    // EXP56: a depth target larger than bound color targets still gets its whole contents
    // overwritten by a full depth clear whose own scissor reaches the depth target's full area.
    if (verdict == ClearCover::Verdict::Area && target->is_depth_stencil && RtChurnEnabled() &&
        ClearCover::Evaluate(*target->clear, ClearCover::Area{facts.width, facts.height}, facts) ==
            ClearCover::Verdict::Covers) {
        verdict = ClearCover::Verdict::Covers;
        ++rt_churn_depth_skip;
    }
    const bool covers = verdict == ClearCover::Verdict::Covers && !receives_contents;
    if (!stats) {
        return covers;
    }
    // Statistics (P8, metric 9). The reason is the first one that holds: what the clear leaves out, then what the
    // image receives from another one.
    const size_t reason = verdict != ClearCover::Verdict::Covers ? static_cast<size_t>(verdict)
                          : receives_contents ? static_cast<size_t>(ClearCover::Verdict::Count)
                                              : size_t{0};
    BackStats::Add(BackStats::shared.render_targets_created_in_clear[reason], 1);
    join_clear_reason_stats = reason;
    if (verdict == ClearCover::Verdict::Area && target->is_depth_stencil &&
        ClearCover::Evaluate(*target->clear, ClearCover::Area{facts.width, facts.height}, facts) ==
            ClearCover::Verdict::Covers) {
        // Statistics (7.10.19, step 3b): the only thing against this depth target is that it is larger than the
        // area every bound target has; the clear itself would reach all of it.
        BackStats::Add(BackStats::shared.render_targets_depth_larger_than_area, 1);
    }
    if (!covers) {
        return false;
    }
    BackStats::Add(BackStats::shared.render_target_covered_bytes, image.guest_size_bytes);
    // What step 2 of the design would reach (7.10.11): the registered images whose guest range lies whole inside the
    // new one's. Counted only; nothing is deleted. The new image is not registered yet, so it is not among them.
    u64 contained = 0;
    u64 contained_bytes = 0;
    ForEachImageInRegion(image.cpu_addr, image.guest_size_bytes, [&](ImageId, ImageBase& other) {
        if (!ClearCover::Discardable(DiscardCandidate(other.flags))) {
            return;
        }
        if (ClearCover::RangeInside(other.cpu_addr, other.cpu_addr_end, image.cpu_addr,
                                    image.cpu_addr_end)) {
            ++contained;
            contained_bytes += other.guest_size_bytes;
        }
    });
    BackStats::Add(BackStats::shared.images_inside_covered_target, contained);
    BackStats::Add(BackStats::shared.images_inside_covered_target_bytes, contained_bytes);
    return true;
}

template <class P>
bool TextureCache<P>::IsFullClear(ImageViewId id) {
    if (!id) {
        return true;
    }
    const ImageViewBase& image_view = slot_image_views[id];
    const ImageBase& image = slot_images[image_view.image_id];
    const Extent3D size = image_view.size;
    const auto& regs = maxwell3d->regs;
    const auto& scissor = regs.scissor_test[0];
    if (image.info.resources.levels > 1 || image.info.resources.layers > 1) {
        // Images with multiple resources can't be cleared in a single call
        return false;
    }
    if (regs.clear_control.use_scissor == 0) {
        // If scissor testing is disabled, the clear is always full
        return true;
    }
    // Make sure the clear covers all texels in the subresource
    return scissor.min_x == 0 && scissor.min_y == 0 && scissor.max_x >= size.width &&
           scissor.max_y >= size.height;
}

template <class P>
void TextureCache<P>::CreateChannel(struct Tegra::Control::ChannelState& channel) {
    VideoCommon::ChannelSetupCaches<TextureCacheChannelInfo>::CreateChannel(channel);
    ++bank_generation; // Channel states may have moved
    ++view_generation;
    const auto it = channel_map.find(channel.bind_id);
    auto* this_state = &channel_storage[it->second];
    const auto& this_as_ref = address_spaces[channel.memory_manager->GetID()];
    this_state->gpu_page_table = &gpu_page_table_storage[this_as_ref.storage_id * 2];
    this_state->sparse_page_table = &gpu_page_table_storage[this_as_ref.storage_id * 2 + 1];
}

/// Bind a channel for execution.
template <class P>
void TextureCache<P>::OnGPUASRegister([[maybe_unused]] size_t map_id) {
    gpu_page_table_storage.emplace_back();
    gpu_page_table_storage.emplace_back();
}

template <class P>
void TextureCache<P>::OnBindlessImageViewDeleted(ImageViewId image_view_id) {
    if (!bindless_heap_ever_used || !image_view_id) {
        return;
    }
    const auto it = bindless_view_to_slots.find(image_view_id);
    if (it == bindless_view_to_slots.end()) {
        return;
    }
    for (const u32 slot : it->second) {
        if (slot < bindless_slot_views.size() && bindless_slot_views[slot] == image_view_id) {
            bindless_slot_views[slot] = ImageViewId{};
        }
        if (slot < bindless_shadow_tics.size()) {
            std::memset(&bindless_shadow_tics[slot], 0, sizeof(TICEntry));
        }
        bindless_pending_null_slots.push_back(slot);
    }
    bindless_view_to_slots.erase(it);
    bindless_active_slots_dirty = true;
    bindless_heap_dirty.store(true, std::memory_order_relaxed);
}

template <class P>
typename TextureCache<P>::BindlessDescriptorSet TextureCache<P>::SyncBindlessTextureHeap(
    bool compute) {
    if constexpr (requires { runtime.BindlessHeapDescriptorSet(); }) {
        using Runtime = typename P::Runtime;
        using ImageUpdate = typename Runtime::BindlessImageUpdate;
        using SamplerUpdate = typename Runtime::BindlessSamplerUpdate;

        const auto heap_set = runtime.BindlessHeapDescriptorSet();
        if (!heap_set || channel_state == nullptr || gpu_memory == nullptr) {
            return decltype(heap_set){};
        }
        bindless_heap_ever_used = true;

        const auto& tic_table =
            compute ? channel_state->compute_image_table : channel_state->graphics_image_table;
        const auto& tsc_table =
            compute ? channel_state->compute_sampler_table : channel_state->graphics_sampler_table;
        const GPUVAddr tic_addr = tic_table.current_gpu_addr;
        const u32 tic_count =
            tic_addr != 0 ? (std::min)(tic_table.current_limit + 1U,
                                       Shader::Info::BINDLESS_TEXTURE_COUNT)
                          : 0U;
        const GPUVAddr tsc_addr = tsc_table.current_gpu_addr;
        const u32 tsc_count =
            tsc_addr != 0 ? (std::min)(tsc_table.current_limit + 1U,
                                       Shader::Info::BINDLESS_SAMPLER_COUNT)
                          : 0U;

        const bool channel_changed = bindless_channel_id != current_channel_id;
        const bool tic_changed =
            channel_changed || bindless_tic_addr != tic_addr || bindless_tic_limit != tic_count;
        const bool tsc_changed =
            channel_changed || bindless_tsc_addr != tsc_addr || bindless_tsc_limit != tsc_count;

        if (tic_changed) {
            if (channel_changed || bindless_tic_addr != tic_addr) {
                for (const u32 slot : bindless_active_slots) {
                    if (slot < bindless_slot_views.size() && bindless_slot_views[slot]) {
                        bindless_pending_null_slots.push_back(slot);
                    }
                }
                bindless_slot_views.clear();
                bindless_active_slots.clear();
                bindless_view_to_slots.clear();
                bindless_active_slots_dirty = false;
                bindless_shadow_tics.clear();
                bindless_tic_page_nonzero.clear();
            } else if (tic_count < bindless_slot_views.size()) {
                for (u32 slot = tic_count; slot < bindless_slot_views.size(); ++slot) {
                    if (const ImageViewId old_id = bindless_slot_views[slot]; old_id) {
                        if (auto vit = bindless_view_to_slots.find(old_id);
                            vit != bindless_view_to_slots.end()) {
                            auto& slots = vit->second;
                            slots.erase(std::remove(slots.begin(), slots.end(), slot), slots.end());
                            if (slots.empty()) {
                                bindless_view_to_slots.erase(vit);
                            }
                        }
                        bindless_slot_views[slot] = ImageViewId{};
                        bindless_pending_null_slots.push_back(slot);
                        bindless_active_slots_dirty = true;
                    }
                }
            }
            bindless_tic_addr = tic_addr;
            bindless_tic_limit = tic_count;
            bindless_shadow_tics.resize(tic_count);
            bindless_slot_views.resize(tic_count);
            bindless_heap_dirty.store(true, std::memory_order_relaxed);
        }
        if (tsc_changed) {
            if (channel_changed || bindless_tsc_addr != tsc_addr) {
                bindless_shadow_tscs.clear();
                bindless_tsc_page_nonzero.clear();
            }
            bindless_tsc_addr = tsc_addr;
            bindless_tsc_limit = tsc_count;
            bindless_shadow_tscs.resize(tsc_count);
            bindless_heap_dirty.store(true, std::memory_order_relaxed);
        }
        bindless_channel_id = current_channel_id;

        const auto is_all_zero32 = [](const void* ptr) noexcept -> bool {
            std::array<u64, 4> words;
            std::memcpy(words.data(), ptr, sizeof(words));
            return (words[0] | words[1] | words[2] | words[3]) == 0;
        };

        const auto is_candidate_tic = [&](const TICEntry& tic) noexcept -> bool {
            if (is_all_zero32(&tic) || static_cast<u32>(tic.format.Value()) == 0) {
                return false;
            }
            if (tic.IsBuffer() || (!tic.IsBlockLinear() && !tic.IsPitchLinear())) {
                return false;
            }
            if (tic.msaa_mode != Tegra::Texture::MsaaMode::Msaa1x1) {
                return false;
            }
            const GPUVAddr addr = tic.Address();
            if (addr == 0 || addr >= (1ULL << 40)) {
                return false;
            }
            const u32 width = tic.Width();
            const u32 height = tic.Height();
            const u32 depth = tic.Depth();
            if (width == 0 || height == 0 || depth == 0 || width > 16384 || height > 16384 ||
                depth > 2048) {
                return false;
            }
            using Tegra::Texture::TextureType;
            if (tic.IsPitchLinear()) {
                if ((tic.texture_type != TextureType::Texture2D &&
                     tic.texture_type != TextureType::Texture2DNoMipmap) ||
                    tic.Pitch() == 0) {
                    return false;
                }
            }
            TextureType tex_type = tic.texture_type;
            if (depth > 1 || tic.BaseLayer() != 0) {
                switch (tex_type) {
                case TextureType::Texture1D:
                    tex_type = TextureType::Texture1DArray;
                    break;
                case TextureType::Texture2D:
                    tex_type = TextureType::Texture2DArray;
                    break;
                case TextureType::TextureCubemap:
                    tex_type = TextureType::TextureCubeArray;
                    break;
                default:
                    break;
                }
            }
            switch (tex_type) {
            case TextureType::Texture1D:
                return tic.BaseLayer() == 0 && height == 1 && depth == 1;
            case TextureType::Texture1DArray:
                return height == 1;
            case TextureType::Texture2D:
            case TextureType::Texture2DNoMipmap:
            case TextureType::TextureCubemap:
                return depth == 1;
            case TextureType::Texture2DArray:
                return true;
            case TextureType::Texture3D:
                return tic.BaseLayer() == 0;
            case TextureType::TextureCubeArray:
                return tic.load_store_hint == 0;
            default:
                return false;
            }
        };

        const auto assign_slot_view = [&](u32 slot, ImageViewId new_id) {
            const ImageViewId old_id = bindless_slot_views[slot];
            if (old_id == new_id) {
                return;
            }
            if (old_id) {
                if (auto vit = bindless_view_to_slots.find(old_id);
                    vit != bindless_view_to_slots.end()) {
                    auto& slots = vit->second;
                    slots.erase(std::remove(slots.begin(), slots.end(), slot), slots.end());
                    if (slots.empty()) {
                        bindless_view_to_slots.erase(vit);
                    }
                }
            }
            bindless_slot_views[slot] = new_id;
            if (new_id) {
                bindless_view_to_slots[new_id].push_back(slot);
                if (!old_id) {
                    bindless_active_slots.push_back(slot);
                }
            } else if (old_id) {
                bindless_active_slots_dirty = true;
            }
        };

        if (bindless_heap_dirty.exchange(false, std::memory_order_acq_rel) ||
            !bindless_pending_null_slots.empty()) {
            std::vector<SamplerUpdate> sampler_updates;
            std::vector<u32> updated_tic_slots;

            // Scan TSC pool page-by-page.
            if (tsc_count > 0) {
                const size_t num_chunks =
                    Common::DivCeil<size_t>(tsc_count, Core::Memory::YUZU_PAGESIZE / sizeof(TSCEntry)) +
                    1;
                if (bindless_tsc_page_nonzero.size() < num_chunks) {
                    bindless_tsc_page_nonzero.resize(num_chunks, 0);
                }
                u32 slot = 0;
                size_t chunk_idx = 0;
                while (slot < tsc_count) {
                    const GPUVAddr chunk_gpu = tsc_addr + u64{slot} * sizeof(TSCEntry);
                    const u64 page_rem =
                        Core::Memory::YUZU_PAGESIZE - (chunk_gpu & Core::Memory::YUZU_PAGEMASK);
                    const u32 chunk_entries = (std::min)(
                        tsc_count - slot,
                        (std::max)(1U, static_cast<u32>(page_rem / sizeof(TSCEntry))));
                    const size_t chunk_bytes = size_t{chunk_entries} * sizeof(TSCEntry);
                    const u8* const host = gpu_memory->GetPointer(chunk_gpu);
                    if (host == nullptr) {
                        if (bindless_tsc_page_nonzero[chunk_idx] != 0) {
                            for (u32 i = 0; i < chunk_entries; ++i) {
                                const u32 s = slot + i;
                                if (!is_all_zero32(&bindless_shadow_tscs[s])) {
                                    std::memset(&bindless_shadow_tscs[s], 0, sizeof(TSCEntry));
                                    sampler_updates.push_back({.slot = s, .sampler = {}});
                                }
                            }
                            bindless_tsc_page_nonzero[chunk_idx] = 0;
                        }
                    } else if (std::memcmp(host, &bindless_shadow_tscs[slot], chunk_bytes) != 0) {
                        bool any_nonzero = false;
                        for (u32 i = 0; i < chunk_entries; ++i) {
                            const u32 s = slot + i;
                            TSCEntry live_tsc;
                            std::memcpy(&live_tsc, host + size_t{i} * sizeof(TSCEntry),
                                        sizeof(TSCEntry));
                            const bool live_zero = is_all_zero32(&live_tsc);
                            any_nonzero |= !live_zero;
                            if (std::memcmp(&live_tsc, &bindless_shadow_tscs[s], sizeof(TSCEntry)) ==
                                0) {
                                continue;
                            }
                            bindless_shadow_tscs[s] = live_tsc;
                            if (live_zero) {
                                sampler_updates.push_back({.slot = s, .sampler = {}});
                            } else {
                                const SamplerId sampler_id = FindSampler(live_tsc, compute);
                                sampler_updates.push_back(
                                    {.slot = s, .sampler = slot_samplers[sampler_id].Handle()});
                            }
                        }
                        bindless_tsc_page_nonzero[chunk_idx] = any_nonzero ? 1 : 0;
                    }
                    slot += chunk_entries;
                    ++chunk_idx;
                }
            }

            // Scan TIC pool page-by-page. Repeat up to 4 passes if JoinImages deletes an earlier
            // view during this scan (OnBindlessImageViewDeleted zeroes its shadow and re-sets dirty).
            if (tic_count > 0) {
                const size_t num_chunks =
                    Common::DivCeil<size_t>(tic_count, Core::Memory::YUZU_PAGESIZE / sizeof(TICEntry)) +
                    1;
                if (bindless_tic_page_nonzero.size() < num_chunks) {
                    bindless_tic_page_nonzero.resize(num_chunks, 0);
                }
                for (u32 pass = 0; pass < 4; ++pass) {
                    u32 slot = 0;
                    size_t chunk_idx = 0;
                    while (slot < tic_count) {
                        const GPUVAddr chunk_gpu = tic_addr + u64{slot} * sizeof(TICEntry);
                        const u64 page_rem =
                            Core::Memory::YUZU_PAGESIZE - (chunk_gpu & Core::Memory::YUZU_PAGEMASK);
                        const u32 chunk_entries = (std::min)(
                            tic_count - slot,
                            (std::max)(1U, static_cast<u32>(page_rem / sizeof(TICEntry))));
                        const size_t chunk_bytes = size_t{chunk_entries} * sizeof(TICEntry);
                        const u8* const host = gpu_memory->GetPointer(chunk_gpu);
                        if (host == nullptr) {
                            if (bindless_tic_page_nonzero[chunk_idx] != 0) {
                                for (u32 i = 0; i < chunk_entries; ++i) {
                                    const u32 s = slot + i;
                                    if (!is_all_zero32(&bindless_shadow_tics[s])) {
                                        std::memset(&bindless_shadow_tics[s], 0, sizeof(TICEntry));
                                        if (bindless_slot_views[s]) {
                                            assign_slot_view(s, ImageViewId{});
                                            updated_tic_slots.push_back(s);
                                        }
                                    }
                                }
                                bindless_tic_page_nonzero[chunk_idx] = 0;
                            }
                        } else if (std::memcmp(host, &bindless_shadow_tics[slot], chunk_bytes) !=
                                   0) {
                            bool any_nonzero = false;
                            for (u32 i = 0; i < chunk_entries; ++i) {
                                const u32 s = slot + i;
                                TICEntry live_tic;
                                std::memcpy(&live_tic, host + size_t{i} * sizeof(TICEntry),
                                            sizeof(TICEntry));
                                const bool live_zero = is_all_zero32(&live_tic);
                                any_nonzero |= !live_zero;
                                if (std::memcmp(&live_tic, &bindless_shadow_tics[s],
                                                sizeof(TICEntry)) == 0) {
                                    continue;
                                }
                                bindless_shadow_tics[s] = live_tic;
                                ImageViewId new_view_id{};
                                if (is_candidate_tic(live_tic) &&
                                    IsValidEntry(*gpu_memory, live_tic)) {
                                    const auto [pair, is_new_tc] =
                                        channel_state->image_views.try_emplace(live_tic);
                                    if (is_new_tc) {
                                        pair->second = CreateImageView(live_tic);
                                        if (pair->second != NULL_IMAGE_VIEW_ID) {
                                            image_view_descriptors.Record(
                                                pair->second, current_channel_id, live_tic);
                                        }
                                    }
                                    const ImageViewId candidate_id = pair->second;
                                    if (candidate_id && candidate_id != NULL_IMAGE_VIEW_ID) {
                                        const ImageView& view = slot_image_views[candidate_id];
                                        if (!view.IsBuffer() && view.image_id &&
                                            slot_images[view.image_id].info.num_samples == 1) {
                                            PrepareImageView(candidate_id, false, false);
                                            if (slot_image_views.contains(candidate_id)) {
                                                new_view_id = candidate_id;
                                            }
                                        }
                                    }
                                }
                                if (bindless_slot_views[s] != new_view_id || new_view_id) {
                                    assign_slot_view(s, new_view_id);
                                    updated_tic_slots.push_back(s);
                                }
                            }
                            bindless_tic_page_nonzero[chunk_idx] = any_nonzero ? 1 : 0;
                        }
                        slot += chunk_entries;
                        ++chunk_idx;
                    }
                    if (!bindless_heap_dirty.exchange(false, std::memory_order_acq_rel)) {
                        break;
                    }
                }
            }

            // Merge any deleted slots pending nullification and deduplicate before writing descriptors.
            for (const u32 slot : bindless_pending_null_slots) {
                updated_tic_slots.push_back(slot);
            }
            bindless_pending_null_slots.clear();

            std::vector<ImageUpdate> image_updates;
            if (!updated_tic_slots.empty()) {
                std::ranges::sort(updated_tic_slots);
                updated_tic_slots.erase(std::ranges::unique(updated_tic_slots).begin(),
                                        updated_tic_slots.end());
                image_updates.reserve(updated_tic_slots.size());
                for (const u32 s : updated_tic_slots) {
                    ImageUpdate upd{.slot = s};
                    if (s < bindless_slot_views.size() && bindless_slot_views[s]) {
                        const ImageView& view = slot_image_views[bindless_slot_views[s]];
                        for (size_t b = 0; b < Runtime::BindlessTextureTypes.size(); ++b) {
                            upd.views[b] = view.Handle(Runtime::BindlessTextureTypes[b]);
                        }
                    }
                    image_updates.push_back(upd);
                }
            }
            if (!image_updates.empty() || !sampler_updates.empty()) {
                runtime.UpdateBindlessHeap(image_updates, sampler_updates);
            }
        }

        if (bindless_active_slots_dirty) {
            std::erase_if(bindless_active_slots, [&](u32 s) {
                return s >= bindless_slot_views.size() || !bindless_slot_views[s];
            });
            bindless_active_slots_dirty = false;
        }

        const bool need_prepare = bank_generation != bindless_heap_bank_gen ||
                                  modification_tick != bindless_heap_mod_tick;
        const bool need_lru = frame_tick != bindless_heap_lru_frame;
        if (need_prepare || need_lru) {
            for (const u32 s : bindless_active_slots) {
                if (s >= bindless_slot_views.size()) {
                    continue;
                }
                const ImageViewId view_id = bindless_slot_views[s];
                if (!view_id) {
                    continue;
                }
                const ImageView& view = slot_image_views[view_id];
                if (!view.image_id) {
                    continue;
                }
                Image& img = slot_images[view.image_id];
                if (need_lru) {
                    lru_cache.Touch(img.lru_index, frame_tick);
                }
                if (need_prepare && (True(img.flags & ImageFlagBits::CpuModified) ||
                                     !img.aliased_images.empty())) {
                    PrepareImageView(view_id, false, false);
                }
            }
            bindless_heap_bank_gen = bank_generation;
            bindless_heap_mod_tick = modification_tick;
            bindless_heap_lru_frame = frame_tick;
        }

        return heap_set;
    } else {
        return BindlessDescriptorSet{};
    }
}

} // namespace VideoCommon

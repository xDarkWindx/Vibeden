// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#if defined(ARCHITECTURE_x86_64)
#ifdef _MSC_VER
#include <intrin.h>
#else
#include <x86intrin.h>
#endif
#endif

#include "common/common_types.h"
#include "core/hardware_properties.h"
#include "video_core/back_stats_selection.h"
#include "video_core/buffer_cache/write_page_census.h"
#include "video_core/draw_end_outcomes.h"
#include "video_core/draw_path_stats.h"
#include "video_core/draw_sides.h"
#include "video_core/draw_shortcuts.h"
#include "video_core/engines/acquire_answer.h"
#include "video_core/ring_publish.h"
#include "video_core/ring_shortcuts.h"
#include "video_core/buffer_cache/geometry_binding_memo.h"
#include "video_core/fence_wait_stats.h"
#include "video_core/forced_wait_slice.h"
#include "video_core/texture_cache/collector_budget.h"
#include "video_core/texture_cache/video_memory_census.h"
#include "video_core/unified_memory_eligibility.h"
#include "video_core/gpu_wait_origins.h"
#include "video_core/gpu_written_list_indirect.h"
#include "video_core/guest_callback_stats.h"
#include "video_core/held_shape.h"
#include "video_core/macro_on_back.h"
#include "video_core/macro_read_md.h"
#include "video_core/qmd_read.h"
#include "video_core/inline_upload_runs.h"
#include "video_core/macro_read_sim.h"
#include "video_core/register_write_stats.h"
#include "video_core/shader_build_stats.h"
#include "video_core/work_outcomes.h"

// Where the thread that prepares draws (the GPU back thread with the split, the GPU thread
// without it) spends its time, and what it waits for (docs/back-thread-split-plan.md, phase 0).
// EDEN_BACK_THREAD_STATS=<parts> logs it every 4 s: a level (1|basic, 2|medium, 3|full), groups and `verify`, which also
// serializes the stamps (lfence before rdtsc) and checks the binding memos (docs/back-thread-split-plan.md 3.29;
// video_core/back_stats_selection.h). Off, every probe is one load and a branch.
//
// Ownership: DrawThread is touched only by the thread that prepares draws (one at a time: the
// split hands it over with a join or a drain). Everything other threads write is in Shared, as
// relaxed atomics: each value is atomic by itself and a report a chunk late does not matter.
// The draw spans (Mark) are the one exception (docs/critical-path-study.md 10.95): they go to the calling thread's
// collector (span_collector), which is draw_thread's on every thread but the render thread inside a posted draw (RenderSpans).
namespace VideoCommon::BackStats {

/// 0 off, 1 on, 2 on with the verification (the part `verify`: serialized stamps, binding memos checked). The level and
/// the groups of the report are not here: they decide only which report lines print (LinePrints, back_thread_stats.cpp).
extern const int mode;

[[nodiscard]] inline bool Enabled() {
    return mode != 0;
}

/// docs/speed-round.md V10.7: BackStatsSelection::ProbeBits of the process's selection, read once with it like `mode`.
/// Not const only because the back-stats harness sets the selection; nothing else writes it.
extern std::uint64_t probe_lines;

/// Whether a probe that only feeds a report line of `group` and `level` runs: the line prints with the selection (its
/// level asked, or its group). docs/back-thread-split-plan.md 3.38: every probe asks this with the group and level of the
/// cheapest line it feeds; Enabled() is left for the counters of the basic lines and the alarms (the sites and their
/// reasons: tools/stats-sites/enabled-sites.tsv, kept by tools/stats-sites/stats_sites.py).
[[nodiscard]] inline bool Probes(BackStatsSelection::Group group, BackStatsSelection::Level level) {
    return BackStatsSelection::ProbeBit(probe_lines, group, level);
}

/// 3.38: the draw spans (Mark) feed the medium spans line and, through draw_thread.draw, the full texture split of V10.3
/// item 3; the basic level times a draw with its two PrepareDraw stamps only.
[[nodiscard]] inline bool SpanProbes() {
    return Probes(BackStatsSelection::Group::Perf, BackStatsSelection::Level::Medium) ||
           Probes(BackStatsSelection::Group::Textures, BackStatsSelection::Level::Full);
}

/// 3.38: the cache lock timers (LockTimer) feed the medium "Cache locks" line and the full "Lock waits by guest core".
[[nodiscard]] inline bool LockProbes() {
    return Probes(BackStatsSelection::Group::Perf, BackStatsSelection::Level::Medium) ||
           Probes(BackStatsSelection::Group::Held, BackStatsSelection::Level::Full);
}

/// Inventory 7.9.37 (7.9-D24): with mode 2 (the part `verify`), every hit of a binding memo is computed again and compared; a difference is
/// counted in the "Native storage bindings" line and the first of each memo is logged. Costs the computation the memo
/// saves, so only for checking.
[[nodiscard]] inline bool VerifyBindingMemos() {
    return mode == 2;
}

/// docs/draw-path-plan.md 11.3 (E2a): with mode 2 (the part `verify`), a guest write the held-write mirror answers "held"
/// is also asked under the buffer cache lock through the same question without effects (registered and GPU-modified);
/// a difference is counted and logged. Costs the lock the mirror saves, so only for checking.
[[nodiscard]] inline bool VerifyHeldMirror() {
    return mode == 2;
}

/// A time stamp in ticks (the TSC on x86-64, steady_clock elsewhere); the report calibrates them.
/// Unserialized rdtsc may move by tens of cycles: meaningful for buckets summed over thousands of
/// draws, not for a single short span.
[[nodiscard]] inline u64 Stamp() {
#if defined(ARCHITECTURE_x86_64)
    if (mode == 2) {
        _mm_lfence();
    }
    return __rdtsc();
#else
    return static_cast<u64>(std::chrono::steady_clock::now().time_since_epoch().count());
#endif
}

/// Where a held guest write came from (core/memory.cpp HandleRasterizerWrite), for the 2 KiB statistics.
enum class DirtySource : u8 { WriteT, WriteBlock, ZeroBlock, CacheOp, Exclusive, Other, Count };

/// Consecutive spans of RasterizerVulkan::PrepareDraw, each attributed by Mark to one bucket.
enum Draw : u32 {
    FlushWork,     ///< FlushWork (dispatching to the worker, flushing every 4096 draws)
    FlushCaching,  ///< gpu_memory->FlushCaching (accumulated invalidations)
    Pipeline,      ///< pipeline_cache.CurrentGraphicsPipeline
    QueryPrepare,  ///< query_cache.PrepareCounter: sample pressure (seal, drain) before the cache locks
    LockWait,      ///< Acquiring buffer_cache.mutex + texture_cache.mutex
    PostEntry,     ///< L4-0 (32.53): a posted draw from TryPostDraw's entry to its Configure (slot and descriptor-room
                   ///< waits, the pipeline lookup), without CaptureHandles and the lock (10.95); also counted by the
                   ///< wait line. On R (10.95): PlayDraw's entry, the view update and the carried operations
    CaptureHandles, ///< 10.95 item 5: GraphicsPipeline::CaptureHandles of a posted draw (TryPostDraw)
    Setup,         ///< ConfigureImpl: VPRS, SynchronizeDescriptors, uniform buffer state
    StorageBind,   ///< ConfigureImpl: binding storage buffers
    Handles,       ///< ConfigureImpl: texture handles, compact tables
    Resolve,       ///< ConfigureImpl: view and sampler resolution, banks
    BindStage,     ///< ConfigureImpl: texture and image buffers
    Buffers,       ///< UpdateGraphicsBuffers, BindHostGeometryBuffers, descriptor queue Acquire
    StageBuffers,  ///< BindHostStageBuffers
    PushImages,    ///< PushImageDescriptors
    SideJoin,      ///< draw_sides=parallel (draw-path-plan 26): the back in Join, waiting for the helper and serving it
    PostConfigure, ///< PostCopyBarrier, UpdateRenderTargets, CheckFeedbackLoop
    DescCompare,   ///< ConfigureDraw: comparing the payload with the last one
    DescAllocate,  ///< DescriptorBufferRing::Allocate
    DescWrite,     ///< WriteDescriptorBuffer
    DescAssign,    ///< Keeping the payload (last_descriptor_payload.assign)
    DescRecord,    ///< Rest of ConfigureDraw: render pass, pipeline and state updates, Record
    DynamicStates, ///< UpdateDynamicStates
    Queries,       ///< Query segment, transform feedback, counters
    DrawFunc,      ///< Recording the draw
    FlushStorage,  ///< FlushStorageWrites
    Tail,          ///< Early exits, failed configures, up to releasing the locks
    Unlock,        ///< Releasing the cache locks (wakes a waiting guest thread, if any)
    TickWork,      ///< gpu.TickWork at the end
    DrawCount,
};

/// docs/critical-path-study.md 10.95: the draw spans of one thread: the end of its last span and the time of each bucket.
struct SpanCollector {
    u64 last{};
    std::array<u64, DrawCount> draw{};
};

/// The draw-preparing thread's own counters (see the ownership note above). Its spans (the base) are E's collector.
struct DrawThread : SpanCollector {
    u64 draws{};
    WorkOutcomes::Counters work_outcomes{};
    u64 prepare{};   ///< Whole PrepareDraw calls
    u64 lock_hold{}; ///< From acquiring the cache locks to releasing them
    u64 back_busy{}; ///< GpuSplit::BackLoop executing entries
    u64 back_idle{}; ///< ... spinning or sleeping
    bool back_loop{}; ///< BackLoop ran in this window
    u64 back_idle_episodes{}; ///< Times BackLoop found the ring empty
    u64 back_slept{};         ///< ... and went to sleep after spinning
    u64 back_sleep_ticks{};   ///< PD2-E5-D1: ticks spent inside that sleep (the wait on the ring's wake word)
    u64 back_wake{};          ///< From the front's wake-up call to the back running again
    u64 back_wake_count{};
    // Descriptors of graphics draws.
    std::array<u64, 4> paths{}; ///< Descriptor buffer, push descriptor, descriptor set, none
    u64 buffer_reused{};
    u64 set_reused{};           ///< Descriptor set draws that kept the last set (same payload)
    u64 set_rebound{};          ///< ... that wrote a new set because the pipeline was bound again
    u64 set_rebound_same{};     ///< ... whose entries equal the pipeline's last set anyway
    u64 buffer_allocated{};
    u64 buffer_entries{};       ///< Entries written into new allocations (one vkGetDescriptorEXT each)
    u64 copied_bytes{};         ///< Cached compact-table entries copied (AddEntries)
    u64 compared_bytes{};
    u64 assigned_bytes{};
    u64 ring_exhausted{};       ///< Descriptor buffer frames that ran out (a Finish each)
    u64 ring_frame_wait{};      ///< Waiting for a reused descriptor buffer frame
    u32 report_check{};
    // Kept across reports.
    u64 draw_serial{};          ///< Draws prepared so far
    // GpuSplit::BackLoop by ring entry: method, macro write, multi-word method, call, other.
    std::array<u64, 5> ring_ticks{};
    std::array<u64, 5> ring_count{};
    u64 sink_ticks{};           ///< Engine::ConsumeSink (inside the method entries)
    u64 last_compute_serial{};  ///< draw_serial at the last compute dispatch
    // Handle tables a compute shader wrote (buffer-backed texture arrays, downloaded per frame).
    u64 table_downloads{};
    u64 table_download_ticks{}; ///< Inside buffer_cache.DownloadMemory (a Finish when GPU-written)
    u64 table_draws_since_compute{}; ///< Draws recorded since the last dispatch, at each download
    u64 table_same{};           ///< The downloaded bytes equal the last download at that address
    u64 table_changed{};
    // CompactTextureTable::Build: elements whose (TIC, TSC, excluded) changed since the last build.
    u64 builds{};
    u64 build_elements{};
    u64 build_changed{};
    u64 build_resized{};        ///< Builds with another element count (not compared)
    // View resolution of graphics draws (texture_cache/resolve_stats.h; docs/perf-ledger.md 4, P8).
    u64 resolve_calls{};        ///< FillImageViews calls of graphics draws
    u64 resolve_views{};        ///< Views those calls were asked for
    std::array<u64, 4> resolve_ticks{}; ///< By ResolveStats::Bucket, exclusive of each other
    std::array<u64, 4> resolve_count{};
    u64 resolve_worst_ticks{};  ///< The call with the most work: its work, and what it did
    u64 resolve_worst_created{};
    u64 resolve_worst_uploads{};
    u64 resolve_worst_upload_bytes{};
    u64 resolve_worst_new_entries{};
    DrawEndOutcomes::Counters draw_end{}; ///< D4: where each draw.end went (engines/draw_manager.cpp)
    /// docs/speed-round.md V10.3 item 1: the bytes the fast uniform path copied for the draw being configured, hashed
    /// (GraphicsPipeline::ConfigureImpl sets it to 0 at its start; BindHostGraphicsUniformBuffer chains them).
    u64 uniform_bytes_hash{};
    /// V10.3 item 3 (gate G1): the handles, resolve and push images spans of draws with a compact table and without.
    DrawPathStats::TableSplit table_split{};
    /// V10.3 item 2: the fast uniform path's copies (BindHostGraphicsUniformBuffer): from guest memory into the stream
    /// buffer, and of native root tables; count and bytes.
    u64 uniform_fast_calls{}, uniform_fast_bytes{}, uniform_root_calls{}, uniform_root_bytes{};
};
extern DrawThread draw_thread;

inline void NoteWorkOutcome(WorkOutcomes::Event event) {
    if (Enabled()) {
        const auto bucket = WorkOutcomes::Classify(event);
        if (bucket != WorkOutcomes::Bucket::Count) {
            ++draw_thread.work_outcomes[static_cast<std::size_t>(bucket)];
        }
    }
}

enum DescriptorPath : u32 {
    PathBuffer,
    PathPush,
    PathSet,
    PathNone,
};

/// A scheduler wait (Finish, WaitWorker, Wait for a tick).
struct WaitCounters {
    std::atomic<u64> count{};
    std::atomic<u64> ticks{};
    std::atomic<u64> ticks_in_draw_lock{}; ///< While the draw thread held the cache locks
    std::atomic<u64> queue_sum{};          ///< Chunks queued for the worker when the wait began
    std::atomic<u64> queue_max{};
    std::atomic<u64> retained{};           ///< The producer's chunk still held commands
};

struct LockCounters {
    std::atomic<u64> count{};
    std::atomic<u64> ticks{};
};

/// A batch of ranges applied to the caches: how many ranges, how many remain once overlapping
/// and adjacent ones are joined (an exact union, which every cache would treat alike), and how
/// many distinct 4 KiB pages they touch.
struct InvalidationCounters {
    std::atomic<u64> batches{};
    std::atomic<u64> ranges{};
    std::atomic<u64> merged{};
    std::atomic<u64> pages{};
};

/// docs/gpu-produced-data-plan.md 15.13 step 8, 15.9 and 15.15: the consumer of command lists the GPU writes (policy
/// gpu_written_lists). Written by the front (entries, cuts) and by the buffer cache (registry, CPU writes).
struct GpuWrittenListCounters {
    std::atomic<u64> positive{};   ///< Entries executed from composed words (a page with its GPU-written bit)
    std::atomic<u64> resumed{};    ///< ... of them without a copy from the submission (15.13 step 6(ii))
    std::atomic<u64> remapped{};   ///< ... of them whose map generation moved since the submission (6(iii); cmd diag on)
    std::atomic<u64> read_ticks{}; ///< Front time on them: the drain, the download and the composition
    std::atomic<u64> apply_ticks{}; ///< ... of it, applying the held CPU writes before the download (15.42; one per entry)
    std::atomic<u64> gpu_bytes{};  ///< Bytes taken from memory because the GPU wrote them
    std::atomic<u64> cut_points{}; ///< Entries with the sync bit (cuts noted)
    std::atomic<u64> cut_waits{};  ///< Waits for the back to reach a cut, and their time
    std::atomic<u64> cut_ticks{};
    std::atomic<u64> unavailable{};   ///< Positive entries the renderer with the consumer did not compose (CL-B7)
    std::atomic<u64> reach_entries{}; ///< Entries with no GPU-written page and a page a binding reaches past its mark
    std::atomic<u64> cpu_reuse{};  ///< CPU writes over GPU words on known list pages (6(iv), scope of 15.17)
    std::atomic<u64> known_pages{}; ///< Gauge: list pages registered in the session
    // docs/gpu-produced-data-plan.md 15.48 item 1 and 15.51 (a) to (c): what decides the cost path of the consumer.
    std::atomic<u64> in_method{};   ///< Positive entries, not resumed, that start inside a method's data (method_count != 0)
    std::atomic<u64> in_macro{};    ///< ... of them in the data of a 3D macro (the Fritchii filter's candidates, 15.13 step 9)
    std::atomic<u64> in_inline{};   ///< ... of them in the data of a compute inline, non-incrementing (the other candidates)
    std::atomic<u64> downloaded{};  ///< Positive entries whose download found GPU-modified bytes still to copy back (a)
    std::atomic<u64> downloaded_bytes{}; ///< ... the bytes it copied back
    std::atomic<u64> drain_pending{}; ///< Positive entries whose drain found the back with work and waited (b)
    std::atomic<u64> drain_ticks{};   ///< Front time in the drain of positive entries, waited or not (part of read_ticks)
    std::atomic<u64> list_page_writes{}; ///< GPU writes the buffer cache notes that meet a known list page (c)
    // 15.59 (LW-1, gpu_list_reads): one read per cut.
    std::atomic<u64> snapshot_entries{};    ///< Positive entries composed from the front's snapshot (no drain, no cache)
    std::atomic<u64> snapshots_first{};     ///< Snapshots taken: none yet
    std::atomic<u64> snapshots_epoch{};     ///< ... a cut (or a start or stop of the split) since the last one
    std::atomic<u64> snapshots_outside{};   ///< ... a page of the entry outside the last one
    std::atomic<u64> snapshots_cpu{};       ///< ... the CPU-overwrite generation moved since the last one
    std::atomic<u64> snapshot_bytes{};      ///< Bytes copied into snapshots
    std::atomic<u64> snapshot_missed{};     ///< Snapshot compositions that read outside its ranges (an error; drained)
    std::atomic<u64> verify_compared{};     ///< gpu_list_reads=verify: entries composed both ways and compared
    std::atomic<u64> verify_different{};    ///< ... of them with different bytes (the drained bytes are used)
    // 15.65 (LW-1c, gpu_list_reads=auto): the rent-or-buy decider, added by the front.
    std::atomic<u64> auto_bought_first{}; ///< Cut epochs closed that bought the snapshot at their first entry
    std::atomic<u64> auto_bought_mid{};   ///< ... that rented first and bought when the rented entries reached b
    std::atomic<u64> auto_rented_only{};  ///< ... that only rented (read per entry)
    std::atomic<u64> auto_refreshes{};    ///< Epochs whose plan a refresh turned around (every 256 or 512)
    std::atomic<u64> auto_retakes{};      ///< Snapshots taken again in a bought epoch (page outside, CPU generation)
    // docs/draw-path-plan.md 32.42 (LW-2 step a, LW2-D1, D4, D5): the producer copies of the list pages.
    std::atomic<u64> copy_flushes{};              ///< Producers (compute, DMA) that recorded copies and flushed
    std::atomic<u64> copy_pages{};                ///< ... the pages they copied
    std::atomic<u64> copy_skipped_unordered{};    ///< AUD-D1: producers inside a posted packet or a draw scope (no copy)
    std::atomic<u64> copy_hits{};                 ///< Snapshot pages read from a copy (no download)
    std::atomic<u64> copy_hits_after_cpu{};       ///< Served copies whose coverage was trimmed by the CPU
    std::atomic<u64> copy_fallbacks_new{};        ///< ... downloaded: no copy of the page yet
    std::atomic<u64> copy_fallbacks_incomplete{}; ///< ... downloaded: the copy does not hold every GPU word
    /// ... downloaded: a mutation since the producer, by video_core/buffer_cache/list_page_copies.h MutationKind.
    std::array<std::atomic<u64>, 7> copy_fallbacks_stale{};
    std::atomic<u64> copy_fallbacks_tick{};       ///< ... downloaded: the copy's tick was not submitted (an error)
    std::atomic<u64> copy_wait_ticks{};           ///< Time waiting for copy ticks, with the cache's lock held (LW2-D4)
    // docs/critical-path-study.md 10.144 (HT1): the handle table as the second reader of those copies; nobody reads them yet.
    std::atomic<u64> ht_pages{};            ///< Gauge: pages registered for the handle table reader
    std::atomic<u64> ht_refused{};          ///< Pages refused at the limit (BufferCache::HANDLE_TABLE_PAGE_LIMIT; also logged)
    std::atomic<u64> ht_noted{};            ///< Registered pages a write noted for the handle table reader (10.156)
    std::atomic<u64> ht_copies{};           ///< Page copies recorded for registered pages
    std::atomic<u64> ht_copy_bytes{};       ///< ... the bytes of the buffers they hold
    std::atomic<u64> ht_producer_no_copy{}; ///< Registered pages a producer wrote that got no copy (unordered, or on no buffer)
    /// The tables of the lent draws by what HandleTableCopies::CheckRange says of them (Verdict order): current, covered in
    /// part, not registered (first sight), registered with no copy, changed since the copy.
    std::array<std::atomic<u64>, 5> ht_checks{};
    /// docs/critical-path-study.md 10.144 (HT2), handle_table_read=verify: what the comparison of the lent draws' downloaded
    /// table ranges with the copies found, in the order of HandleTableCopies::Counter (compared, disagree, bytes, then the
    /// ranges not compared: covered in part, not registered, no copy, changed since the copy, copy tick not done).
    std::array<std::atomic<u64>, 8> ht_verify{};
    std::atomic<u64> ht_disagree_total{}; ///< Disagree, never taken by a window: the game's total (must stay 0)
    // Gauges (last writer), doubles stored as their bits: n_hat, then S, E and C in ticks, then b in entries.
    std::atomic<u64> auto_entries_per_epoch{};
    std::atomic<u64> auto_snapshot_ticks{};
    std::atomic<u64> auto_entry_ticks{};
    std::atomic<u64> auto_compose_ticks{};
    std::atomic<u64> auto_break_even{};
    // Full level: the registry's cost (15.9 item 1, 15.15 step 2).
    std::atomic<u64> bit_marks{};       ///< Ranges marked in the bits
    std::atomic<u64> bit_marks_saved{}; ///< ... spared by the memo
    std::atomic<u64> bit_words{};       ///< Words of the bitmap read by the marking
    std::atomic<u64> word_adds{};       ///< Adds to the provenance
    std::atomic<u64> word_adds_saved{}; ///< ... spared by the memo
    std::atomic<u64> word_intervals{};  ///< Gauge: disjoint ranges of the provenance
    // 15.27 (CL-D10): the observer set of 15.25 item 3.
    std::atomic<u64> reach_marks{};       ///< Ranges marked in the reach bits
    std::atomic<u64> reach_marks_saved{}; ///< ... spared by the memo
    std::atomic<u64> reach_words{};       ///< Words of the bitmap read by the marking
    // 15.36 (CL-D14): the retirement of GPU words by CPU writes the cache applies, only where it searches.
    std::atomic<u64> retire_searches{}; ///< Applied CPU writes that met a list page
    std::atomic<u64> retire_removed{};  ///< ... of them that took bytes out of the provenance (memo emptied)
    std::atomic<u64> retire_ticks{};    ///< Time in those searches
};

/// docs/critical-path-study.md 8.6, SL-5 (gpu_written_lists=indirect): the GPU-written entries carried without a read
/// back, and those that fell back to cut. Written by the front (entries, read backs, verify) and the back (snapshots,
/// dispatches). The line `Indirect lists (SL-5)`.
struct ListIndirectCounters {
    std::array<std::atomic<u64>, static_cast<size_t>(ListIndirect::Kind::Count)> candidates{}; ///< GPU-written, by kind
    std::array<std::atomic<u64>, static_cast<size_t>(ListIndirect::Kind::Count)> carried{};    ///< ... carried
    std::array<std::atomic<u64>, static_cast<size_t>(ListIndirect::FallBack::Count)> fell_back{}; ///< GPU-written, read as cut
    std::atomic<u64> words_placed{};       ///< Placeholders the front parsed in place of GPU-written words
    std::atomic<u64> cut_waits_skipped{};  ///< Carried entries that did not wait for the last cut
    std::array<std::atomic<u64>, static_cast<size_t>(ListIndirect::ReadBack::Count)> read_back{}; ///< Concretized
    std::atomic<u64> slots_read{};         ///< Slots read back (front and back), and the time it took
    std::atomic<u64> read_ticks{};
    std::atomic<u64> snapshots{};          ///< The back copied a carried entry's words into its slot on the host GPU
    std::atomic<u64> snapshots_read{};     ///< ... the back read them from guest memory instead (no buffer: waits)
    std::atomic<u64> indirect_dispatches{}; ///< Dispatches whose grid the host GPU took from a slot
    std::atomic<u64> indirect_draws{};      ///< Array draws drawn from a slot's draw command (the draw kind)
    std::atomic<u64> indirect_draws_lent{}; ///< ... of them lent to the render thread
    /// Array draws whose carried words the back read back at the draw, by reason
    std::array<std::atomic<u64>, static_cast<size_t>(ListIndirect::DrawReadBack::Count)> draw_read_back{};
    std::atomic<u64> owed_landed{};  ///< Carried words an inline upload took, copied from the slot in the buffer cache
    std::atomic<u64> owed_written{}; ///< ... the back read the slot and wrote them itself instead (waits)
    std::atomic<u64> verify_compared{};    ///< gpu_list_reads=verify: carried entries read back both ways and compared
    std::atomic<u64> verify_different{};   ///< ... whose slot words differ from the words "cut" reads
};

/// Written by other threads (worker, guest CPU threads, the split's front).
struct Shared {
    GpuWrittenListCounters gpu_lists;
    ListIndirectCounters list_indirect;
    std::atomic<u64> download_invalidations{}; ///< Non-coherent completed staging reads.
    std::atomic<u64> frame{}; ///< TickFrame count of the draw thread
    std::atomic<u64> composite{}; ///< RendererVulkan::Composite (may run on a syncpoint action)
    std::atomic<u64> composite_off_owner{}; ///< Composite off the TickWork thread (inventory 7.8)
    std::atomic<u64> composite_no_owner{};  ///< Composite before any TickWork
    std::atomic<u64> clear{};
    std::atomic<u64> compute{};
    std::atomic<u64> dma{};
    std::atomic<u64> inline_upload{};
    // Vulkan worker.
    std::atomic<u64> worker_busy{};
    std::atomic<u64> worker_idle{};
    std::atomic<u64> worker_chunks{};
    std::atomic<u64> worker_age_max{}; ///< Frames since the oldest command of a chunk was recorded
    std::atomic<u64> submits{};
    std::atomic<u64> flushes_skipped{}; ///< FlushCommands with nothing recorded since the last submit (V3.1)
    std::atomic<u64> submit_latency{}; ///< From recording a submission to running it
    std::atomic<u64> submit_latency_max{};
    std::atomic<u64> dispatches{};
    std::atomic<u64> dispatch_queue_sum{};
    std::atomic<u64> dispatch_queue_max{};
    WaitCounters finish;
    WaitCounters wait_worker;
    WaitCounters wait_tick;       ///< On the draw thread
    WaitCounters wait_tick_other; ///< On other threads (fence release, present, ...)
    std::array<LockCounters, 16> drain_sites{}; ///< GpuSplit::Drain and WaitUntil by caller (DrainSite)
    // Native semaphore acquires after their drain: ready at once, ready after the front released
    // fences (it waited for the GPU with native_acquire_fences=force; it only released what the GPU
    // finished with idle, docs/speed-round.md V1.2), or not ready (the channel is suspended).
    std::atomic<u64> acquire_ready{};
    std::atomic<u64> acquire_ready_after_fences{};
    std::atomic<u64> acquire_suspended{};
    /// The front releasing fences at an unmet acquire: ReleaseFences(true) with native_acquire_fences=force,
    /// ReleaseFences(false) with idle (docs/speed-round.md V1.2); with quiet (V9.1) the first when fence work is pending
    /// or unknown, the second when it is quiet; the word read again included.
    std::atomic<u64> acquire_fence_ticks{};
    /// V1.2: the forced waits (ReleaseFences(true)) of a suspended native acquire on an idle turn of the front loop
    /// (once per suspension, native_acquire_fences=idle), and their time. Their D5 notes go to the fence_wait_* below.
    std::atomic<u64> acquire_idle_forced{};
    std::atomic<u64> acquire_idle_force_ticks{};
    /// docs/draw-path-plan.md 32.202: unmet native acquires where native_acquire_fences=idle was in effect as quiet (no
    /// read traps on the channel: native_read_back=fence, or not a native channel).
    std::atomic<u64> acquire_idle_as_quiet{};
    /// XP-3 (draw-path-plan.md 32.136, 32.140; render_thread=on): C2-2, view updates whose shader stages went whole (a
    /// seed) or as changed constant buffer bindings, and those bindings.
    std::atomic<u64> xp3_view_stages_whole{}, xp3_view_stages_delta{}, xp3_view_cbuf_changes{};
    /// C2-4: inline uploads E wrote without catching the render thread up (every page quiet), and those that caught up.
    std::atomic<u64> xp3_inline_without_catch_up{}, xp3_inline_caught_up{};
    /// C2-5: dispatches posted to the render thread, and those run on E after a catch-up.
    std::atomic<u64> xp3_dispatch_posted{}, xp3_dispatch_on_e{};
    /// NAF-M (draw-path-plan.md 32.131): the forced wait of the front split by where its time goes (FenceManager).
    ForcedWaitSlice::TailTotals forced_wait_tail;
    /// D5 (docs/ocarina-walk-design.md 30): the forced fence waits of native acquires (at the acquire with force and
    /// quiet, on the idle turn with idle) by the fence manager's state at the call (FenceWaitStats::Totals, field by field), and
    /// what they delivered.
    std::atomic<u64> fence_wait_quiet{}, fence_wait_pending{}, fence_wait_unknown{}, fence_wait_coalesced{};
    std::array<std::atomic<u64>, static_cast<size_t>(FenceWaitStats::Reason::Count)> fence_wait_reasons{};
    std::atomic<u64> fence_wait_quiet_bytes{}, fence_wait_pending_bytes{};
    std::atomic<u64> fence_wait_quiet_image_bytes{}, fence_wait_pending_image_bytes{};
    std::atomic<u64> fence_wait_quiet_batches{}, fence_wait_pending_batches{};
    /// docs/speed-round.md V9.1: the time of those forced waits by kind (the wait and the read of the word after it),
    /// and the quiet waits native_acquire_fences=quiet skipped at an unmet acquire.
    std::atomic<u64> fence_wait_quiet_ticks{}, fence_wait_pending_ticks{};
    std::atomic<u64> fence_wait_quiet_skipped{};
    /// Never reset (the D5 waits read them before and after), counted where a fence's downloads are written to guest
    /// memory (PopAsyncFlushes): buffer bytes, exact (the buffer cache's copies and the texture cache's buffer
    /// downloads); the guest size of the images written back, a ceiling (it includes the padding a linear image's pitch
    /// leaves, Walk-B8); and query flush batches completed on the host (FenceWaitStats::RunQueryBatch).
    std::atomic<u64> delivered_buffer_bytes_total{}, delivered_image_guest_bytes_total{}, delivered_query_batches_total{};
    // Native acquires after the drain (statistics only; nothing reads the word before it, draw-path-plan.md 28.2).
    std::array<std::atomic<u64>, 3> acquire_ops{}; ///< Equal, greater or equal, mask
    /// Acquires the drained word satisfies at once, by the source of the last release the back executed at that
    /// address (ReleaseSource).
    std::array<std::atomic<u64>, 6> acquire_release_source{};
    /// docs/draw-path-plan.md 27 (C-3 relaxed, policy acquire_answer): the front's answers to native acquires without
    /// the drain, the polls of suspended ones, the drains by reason and verify's disagreements ("Acquire answer" line).
    Tegra::Engines::AcquireAnswer::Counters acquire_answer;
    /// front_publish (video_core/ring_publish.h): the front's publishes by cause and their words ("Split handoffs").
    VideoCommon::RingPublish::Counters ring_publish;
    // Cache locks taken outside draws: by other threads, and by the draw thread itself.
    LockCounters cpu_write;
    LockCounters cached_writes;
    LockCounters other_locks;
    LockCounters draw_thread_locks;
    /// docs/draw-path-plan.md 11.1: the OnCPUWrite and the `other` buckets above by the guest core of the thread that
    /// waited ([core][bucket 0 OnCPUWrite, 1 other]; the last row is every thread that is not a guest core). Only
    /// filled while the line that prints it does.
    std::array<std::array<LockCounters, 2>, Core::Hardware::NUM_CPU_CORES + 1> core_locks;
    // The split's front.
    std::atomic<u64> drains{};
    std::atomic<u64> front_slept{};      ///< Drains in which the front went to sleep after spinning
    std::atomic<u64> front_wake{};       ///< From the back's wake-up call to the front running again
    std::atomic<u64> front_wake_count{};
    std::atomic<u64> drain_to_publish{}; ///< From a drain's end to the front's next publish
    std::atomic<u64> drain_to_publish_count{};
    std::atomic<u64> front_guest_wait{};   ///< The GPU thread (front) waiting for guest submissions
    std::atomic<u64> front_guest_waits{};
    std::atomic<u64> front_pending_sleep{}; ///< ... sleeping 1 ms with a native channel suspended
    /// SL-1 (front_wake=event): the front's waits with a channel suspended: 20 us poll slices that ran out or were woken,
    /// and 500 us sleeps that ran out or were woken. The wakes by origin are FrontWake's own counters.
    std::atomic<u64> front_wake_poll_slices{}, front_wake_poll_woken{}, front_wake_sleep_timeouts{},
        front_wake_sleep_woken{};
    /// SL-2 (release_landing=at-once): deferred reports the publication dropped.
    std::atomic<u64> report_dropped_invalidated{}, report_dropped_suppressed{};
    /// docs/draw-path-plan.md 32.182 (native_read_back=trap, experiment): by the buffer cache, the parts and bytes a GPU write
    /// armed (not armed yet); by the core, its arms, the pages it protected and disarmed (selective protection only), the
    /// arms that dropped the cores' read areas, the arms outside the address space; by the reading guest thread, the reads
    /// that flushed on demand and the ticks they waited; by the back, the flushes for a read that downloaded buffer bytes,
    /// those bytes, and the bytes of the pages read before taken with them (cpu_read_ranges); by the back, the fences that
    /// committed buffer downloads and their bytes (any mode, any channel).
    std::atomic<u64> read_trap_parts_armed{}, read_trap_bytes_armed{}, read_trap_core_arms{}, read_trap_pages_protected{},
        read_trap_pages_disarmed{}, read_trap_area_drops{}, read_trap_arm_outside{}, read_back_reads{},
        read_back_wait_ticks{}, read_back_downloads{}, read_back_bytes{}, read_back_batch_bytes{},
        fence_download_batches{}, fence_download_bytes{};
    /// docs/critical-path-study.md 10.159 SB2-B2 (10.163 section 3), with the statistics on, under the buffer cache's lock:
    /// the bytes a GPU write marked over a fence copy in flight, and the bytes a landing left GPU-written for that reason.
    std::atomic<u64> fence_rewrite_bytes{}, fence_rewrite_kept_bytes{};
    /// docs/critical-path-study.md 10.152 SB2 (download_lots=positional), under the buffer cache's lock: with the statistics
    /// on, the additions that waited in a packet's lot, the lots the back folded before an addition, the lots a commit or an
    /// early copy took, and the bytes of later lots over a copy just recorded (SB2-B2, left GPU-written when it lands);
    /// always counted ("must be 0", each logged once): additions refused by a slot of a packet not played (added to the
    /// cache's lot instead), and lots of played packets a commit left behind.
    std::atomic<u64> download_lots_pending_adds{}, download_lots_back_folds{}, download_lots_taken{},
        download_lots_later_bytes{}, download_lots_slot_refusals{}, download_lots_left_played{};
    /// docs/draw-path-plan.md 32.186: by the reading guest thread, its wait split (ReadOpStamps): from the request to the
    /// start of the sync operation on the serving thread (its queue), the operation without the host GPU waits, those
    /// waits, and from the end of the operation to the reader's wake.
    std::atomic<u64> read_back_queue_ticks{}, read_back_op_ticks{}, read_back_host_ticks{}, read_back_wake_ticks{};
    /// docs/draw-path-plan.md 32.186 (a): by the back, the read downloads (BufferCache::DownloadMemoryForRead with memory
    /// maps), their Finish calls (one at most each) and their CopyBuffer runs (one per buffer run: the Finish count of the
    /// download per range and buffer before).
    std::atomic<u64> read_back_flushes{}, read_back_finishes{}, read_back_buffer_groups{};
    /// docs/draw-path-plan.md 32.186 step 2 (trap-async): by the reading guest thread, its reads served by a read download
    /// in flight (the rest were served synchronously) and the bytes it landed; by the cache, the bytes of downloads in
    /// flight that newer guest bytes replaced before they landed.
    std::atomic<u64> read_back_async_reads{}, read_back_landed_bytes{}, read_back_replaced_bytes{};
    /// docs/draw-path-plan.md 32.216 (D1): by whoever lands a read download (BufferCache::LandReadDownload: the reader, the
    /// back at TickFrame, the sync operation), the landings that wrote over CPU writes still held (not applied by
    /// InvalidateGPUCache yet; GPUDirtyMemoryManager::ForEachHeld, a floor) and those bytes: the landing may have put the
    /// GPU's older bytes over the guest's newer ones.
    std::atomic<u64> read_back_landed_over_held{}, read_back_landed_over_held_bytes{};
    /// docs/draw-path-plan.md 32.188 (trap-early): by the back, the early entries recorded and their bytes, the batches
    /// the staging bound dropped and their bytes; by the reading guest thread, the reads served by bytes landed at the
    /// read (by the read's landing of what the device ran) or before it (early bytes landed earlier); by the back, the
    /// reads served by an early entry in flight, by an earlier read's entry in flight, those that needed a copy of their
    /// own, and the early ticks a read had to submit; the early bytes landed (any thread); the high-water marks of the
    /// staging bytes and entries in flight (the window's max at a record, any mode with read downloads in flight);
    /// trap-early-check: the reads compared, the bytes compared and those that differed, and the reads with a difference.
    std::atomic<u64> read_early_entries{}, read_early_bytes{}, read_early_dropped{}, read_early_dropped_bytes{},
        read_early_served_landed_now{}, read_early_served_landed_before{}, read_early_served_in_flight{},
        read_early_served_read_entry{}, read_early_missed{}, read_early_late_submits{}, read_early_landed_bytes{},
        read_back_staging_max{}, read_back_entries_max{}, read_early_checked{}, read_early_checked_bytes{},
        read_early_check_differ_bytes{}, read_early_check_differ_reads{};
    /// docs/critical-path-study.md 10.3 (diag_ceiling=early-no-flush): the submits the early copies asked for and did not get.
    std::atomic<u64> read_early_flush_skipped{};
    /// docs/critical-path-study.md 10.42 (D1): by whoever lands a read download, the early entries dropped whole because a
    /// byte of them lay over a CPU write still held (always counted), and their bytes; they stay GPU-modified.
    std::atomic<u64> read_early_dropped_over_held{}, read_early_dropped_over_held_bytes{};
    /// docs/critical-path-study.md 10.163 item 2 (LR1, read_landing=batch), always counted, by whoever lands a batch: the
    /// early entries dropped whole only because another entry of their batch marked it (no byte of their own over a held
    /// write, no apply pending), and their bytes; they stay GPU-modified.
    std::atomic<u64> read_early_dropped_for_batch{}, read_early_dropped_for_batch_bytes{};
    /// docs/critical-path-study.md 10.163 item 2 (LR1, read_landing=batch), by whoever lands a batch (Storage, medium):
    /// the batches, their entries and the most in one; the photos of the CPU writes held, the runs they held and the most
    /// in one photo; the time of the batches (Stamp ticks, from before the first photo to after the last report) and the
    /// longest.
    std::atomic<u64> read_landing_batches{}, read_landing_entries{}, read_landing_entries_max{}, read_landing_photos{},
        read_landing_held{}, read_landing_held_max{}, read_landing_ticks{}, read_landing_ticks_max{};
    /// docs/critical-path-study.md 10.164 (GR1, guest_read_protection=verify): set by the core when a process runs verify
    /// (the line prints then).
    std::atomic<bool> guest_read_verify_active{};
    /// docs/critical-path-study.md 10.164 (GR1, verify; Storage, medium, by the arming thread): guest pages the shadow map
    /// armed for buffer owners and for image owners; images that became GPU-modified without forced_flushed (texture
    /// cache); by the reading guest thread: pages a read disarmed, areas handed back that it disarmed (runs, their pages,
    /// runs refused because an arm ran since, 10.178 GR-D5); pages that left the map by uncache or unmap; GetFlushArea
    /// calls compared and what they found (an image, buffer bytes on the read's pages, only beside them).
    std::atomic<u64> grp_buffer_pages_armed{}, grp_image_pages_armed{}, grp_image_transitions{}, grp_read_pages_disarmed{},
        grp_area_disarms{}, grp_area_pages_disarmed{}, grp_area_refused{}, grp_pages_cleared{}, grp_compared{},
        grp_found_image{}, grp_found_buffer{}, grp_found_beside{};
    /// The same, always counted (must be 0): reads whose flush lay on pages none armed, by the site that should have armed;
    /// image arms the core dropped because verify was not in effect there.
    std::atomic<u64> grp_disagree_image{}, grp_disagree_buffer{}, grp_image_arms_dropped{};
    /// The same, always counted: findings on pages none armed when the read looked, armed by the time it compared (an
    /// owner's arm raced the read; not disagree).
    std::atomic<u64> grp_armed_during{};
    /// EDEN_EARLY_LAND_FIRST=1 (critical-path-study 10.125 X2): the batches counted in `read_early_dropped`, told
    /// apart: the queue was full (entries in flight at the limit) or the frame's bytes were over the bound. Zero with
    /// the key off.
    std::atomic<u64> read_early_dropped_queue_full{}, read_early_dropped_over_bytes{};
    /// docs/critical-path-study.md 10.47 and 10.50 (D1), always counted, by whoever lands a read download: the early entries
    /// dropped whole because a Gather had taken writes the caches had not applied (and their bytes); the other landings that
    /// went on in that state (and the bytes written); the landings after which a written piece lay over a CPU write held
    /// (`raced after check`, and the bytes over it); the landings during which a Gather began (`gather during landing`, and
    /// the bytes written: a write may have been taken in the window, crossed or not).
    std::atomic<u64> read_early_dropped_pending_apply{}, read_early_dropped_pending_apply_bytes{},
        read_back_landed_pending_apply{}, read_back_landed_pending_apply_bytes{}, read_back_raced_after_check{},
        read_back_raced_after_check_bytes{}, read_back_gather_during{}, read_back_gather_during_bytes{};
    /// SL-3 (acquire_equal=latched): polls of a suspended equal acquire resumed by the latch, that waited, and drained by
    /// the 1 ms valve; fresh equal acquires answered by the published word and memory, and those where memory disagreed.
    std::atomic<u64> acquire_equal_latch_resumed{}, acquire_equal_poll_waits{}, acquire_equal_valve_drains{},
        acquire_equal_fresh_answered{}, acquire_equal_fresh_memory_differs{};
    /// C-2 (docs/ocarina-walk-design.md 38): draw.end in an instance loop the front left out (Maxwell3D::FrontWrite);
    /// each would have been an instance accumulated on the back (DrawEndOutcomes, the D4 line).
    std::atomic<u64> draw_end_not_sent{};
    // Guest CPU writes to GPU-cached pages (core/memory.cpp HandleRasterizerWrite) and what the
    // buffer cache answered (BufferCache::OnCPUWrite).
    std::atomic<u64> cpu_write_unregistered{}; ///< No buffer there (the texture cache is told)
    std::atomic<u64> cpu_write_held{};         ///< GPU-modified: held until the next submission
    std::atomic<u64> cpu_write_written{};      ///< Marked CPU-modified (the texture cache is told)
    std::atomic<u64> cpu_write_would_hit{};    ///< Held, on one of the core's last 16 held pages
    // docs/draw-path-plan.md 11.3 (E2a), held_write_answer=mirror. The hits are also counted in cpu_write_held (the mirror
    // answered what OnCPUWrite would have answered) and only while the line that prints them does (Probes).
    std::atomic<u64> held_mirror_hits{};        ///< Held without the lock: every page of the write had its bit
    std::atomic<u64> held_verify_checks{};      ///< Mirror hits re-asked under the lock (verify)
    std::atomic<u64> held_verify_disagree{};    ///< ... where the locked question did not say held
    std::atomic<u64> held_verify_disagree_total{}; ///< The same, never taken by a window: process total
    // docs/critical-path-study.md 10.145 (UB1), uniform_keep_index other than sweep: the guest writes NoteUniformWrite asked
    // the uniform keep owner about, by its answer (no keep on the pages, keeps by page, index in doubt and swept), the
    // keeps they ended, and verify's comparisons and disagreements (must be 0). Counted by the buffer cache under its lock
    // and added here once per TickFrame.
    std::atomic<u64> keep_index_asked{}, keep_index_none{}, keep_index_some{}, keep_index_doubt{}, keep_index_ended{},
        keep_index_compared{}, keep_index_disagree{};
    // BufferCache::IsRegionGpuModified (under the buffer cache lock, any thread).
    // Calls the front queues around command lists (any thread runs them without the split).
    std::atomic<u64> list_start{};   ///< GPU::InvalidateGPUCache: applying held guest writes
    std::atomic<u64> list_end{};     ///< FlushCommandsBatched + OnCommandListEnd
    // FenceManager::SignalFenceCoalesced (native QMD release adds): run now or at a fence.
    std::atomic<u64> coalesced_now{};
    std::atomic<u64> coalesced_delayed{};
    std::atomic<u64> fences_signaled{};
    // ReadNativeSemaphoreWord: words read back from a GPU-modified buffer (FlushRegion).
    std::atomic<u64> semaphore_readbacks{};
    std::atomic<u64> semaphore_readback_ticks{};
    InvalidationCounters held_writes;   ///< RasterizerVulkan::OnCachedWrites (guest writes)
    InvalidationCounters flush_caching; ///< RasterizerVulkan::InnerInvalidation (engine writes)
    // Held pieces (core/memory.cpp, just before the Collect) that cross the end of a 2 KiB
    // transformation, and the calls of GPU::InvalidateGPUCache (docs/gpu-contract-inventory.md, 7.4.1).
    std::atomic<u64> dirty_held_calls{};
    std::atomic<u64> dirty_cross_calls{};
    std::atomic<u64> dirty_cross_bytes{};
    std::array<std::atomic<u64>, static_cast<size_t>(DirtySource::Count)> dirty_cross_by_source{};
    // Size and alignment of the held pieces, same point as the counts above (docs/t4-coherence-fix-plan.md, 4).
    HeldShape::Counters<static_cast<size_t>(DirtySource::Count)> held_shape;
    std::atomic<u64> invalidate_total{};
    std::atomic<u64> invalidate_empty{};
    std::atomic<u64> invalidate_data{};
    // Upload reordering (docs/t4-coherence-fix-plan.md, 9.4). PERMISSION: CanReorderUpload at its two callers in
    // buffer_cache.h. EFFECT: the path CopyBuffer took (BufferCacheRuntime::CopyBuffer). Different things.
    std::atomic<u64> reorder_can_n{}, reorder_can_bytes{}, reorder_cannot_n{}, reorder_cannot_bytes{};
    std::atomic<u64> copy_upload_cmdbuf_n{}, copy_upload_cmdbuf_bytes{};
    std::atomic<u64> copy_in_order_upload_n{}, copy_in_order_upload_bytes{};
    std::atomic<u64> copy_in_order_other_n{}, copy_in_order_other_bytes{};
    /// T4.3 M2: begin barriers really recorded into an upload command buffer (counted on the worker, not at the claim of the producer).
    std::atomic<u64> upload_begin_barriers{};
    /// Inventory 7.9.2: native storage bindings (count, and final bound bytes split by written/read; the written bytes are what
    /// MarkWrittenBuffer marks BEFORE the CPU-read filter, not transferred bytes; the line prints them as "bound range", the
    /// size of each use added up, not traffic).
    std::atomic<u64> native_ssbo_bindings{}, native_ssbo_written_bytes{}, native_ssbo_read_bytes{};
    /// Inventory 7.9.19: bytes written native bindings mark (their window), and once-per-frame synchronizations
    /// of what native bindings bind past their window.
    std::atomic<u64> native_ssbo_marked_bytes{}, native_ssbo_far_syncs{};
    /// Native bindings bound through several physical ranges. A native binding should not get there (inventory 7.9.21
    /// question 4, 7.9.22), so this is a guard: expected 0.
    std::atomic<u64> native_ssbo_multi_range{};
    /// Inventory 7.9.22 (M6): uses where a native binding had a part past its window and did not synchronize it on this use
    /// (the once-per-frame claim was already taken): how many, and how many bytes (`size - sync_now`). The read-side relaxation acting.
    std::atomic<u64> native_ssbo_skipped_syncs{}, native_ssbo_skipped_bytes{};
    /// docs/gpu-produced-data-plan.md 15.25 item 2: uses whose synchronization covers a mark past the window, and the bytes.
    std::atomic<u64> native_ssbo_mark_syncs{}, native_ssbo_mark_sync_bytes{};
    /// Inventory 7.9.26: written bindings of native compute dispatches by what decided their mark. Marked by the
    /// resolved write extent (and those bytes); no proven extent in the program; proven, and not resolved for the
    /// dispatch (indirect grid, zero dimension, overflow). The last two mark the window.
    std::atomic<u64> native_ssbo_extent_marks{}, native_ssbo_extent_marked_bytes{};
    std::atomic<u64> native_ssbo_extent_unproven{}, native_ssbo_extent_unresolved{};
    /// Inventory 7.9.37 (P2): native storage bindings looked up in their position's memo, hits and misses; and the
    /// DeviceContiguousSize calls that walked the page table (its only caller is the native storage binding).
    std::atomic<u64> native_storage_memo_calls{}, native_storage_memo_hits{}, native_storage_memo_misses{};
    std::atomic<u64> device_contiguous_walks{};
    /// docs/speed-round.md V8.3 (video_core/contiguous_run_cache.h): changes of a page table (Map, MapSparse, Unmap),
    /// kept runs they dropped (at their start and end), valid runs evicted by a new one, and walks not kept because a
    /// change was in progress or happened during the walk.
    std::atomic<u64> contiguous_mapping_changes{}, contiguous_runs_dropped{};
    std::atomic<u64> contiguous_valid_evicted{}, contiguous_walks_not_kept{};
    /// Inventory 7.9.42: storage bindings whose pointer is a table entry, and those whose entry lies in a range the GPU
    /// wrote (the shader reads that entry from the holder's buffer on the host, the binding from guest memory).
    std::atomic<u64> native_table_entry_bindings{}, native_table_entry_gpu_written{};
    /// Inventory 7.9.50 point 7: dispatches of compute programs with more storage buffers than a graphics stage binds
    /// (32), the storage bindings of those dispatches and how many of them were bound as null. Decides whether the
    /// binding of those programs needs a memo per dispatch.
    std::atomic<u64> wide_compute_dispatches{}, wide_compute_storage_bindings{}, wide_compute_storage_nulls{};
    /// Inventory 7.9.37 (P3): storage resolutions (FindBuffer and ResolveMultiRangeStorage) given by the memo of their
    /// position, and those computed while the memo was in use.
    std::atomic<u64> storage_resolve_memo_hits{}, storage_resolve_memo_misses{};
    /// Inventory 7.9.37 (P4, 7.9-D25): uniform binds kept by the memo of their slot, and those translated while the memo
    /// was in use. Separate from P2 and P3: the memo only pays when a game binds the same range again on every draw.
    std::atomic<u64> uniform_memo_hits{}, uniform_memo_misses{};
    /// docs/speed-round.md V10.3 item 2: those misses by the first part of the key that differed.
    DrawPathStats::UniformMissCounters uniform_misses;
    /// docs/speed-round.md V10.3 item 4: FlushCaching's accumulator additions by origin, and its batches by origin and
    /// effect (MemoryManager::WriteBlockCached and AccumulateInvalidation; RasterizerVulkan::InnerInvalidation).
    DrawPathStats::FlushCounters flush_batches;
    /// docs/draw-path-plan.md 18.2: per cut of the draw path (policy draw_shortcuts), the draws that took it and those
    /// whose old result differed (counted only with the full level of the group descriptors).
    DrawShortcuts::Counters draw_shortcuts;
    /// docs/draw-path-plan.md 18.2 item 5 (ID-0): invalidation batches and inline-upload invalidations that change nothing
    /// in any cache, and the first cache with something in the rest.
    DrawShortcuts::QuietCounters quiet_invalidations;
    /// docs/draw-path-plan.md 23 (RR1, ring_shortcuts): how often each cut of the register writes acted, and the
    /// self-check of the quiet skip of the constant buffer words.
    RingShortcuts::Counters ring_shortcuts;
    /// docs/draw-path-plan.md 32.30 item 2 (BC-G1, geometry_bind_memo): the geometry bindings kept and syncs skipped.
    GeometryBindingMemo::Counters geometry_bind_memo;
    /// Experiment QR-1 (policy qmd_read): the QMD reads of the compute engine, counted only with the policy off "flush".
    QmdRead::Counters qmd_read;
    /// docs/draw-path-plan.md 32.199 (inline_upload_runs): only touched with the policy on run.
    InlineUploadRuns::Counters inline_upload_runs;
    // Texture cache work behind the view resolution (docs/perf-ledger.md 4, P8), from whichever thread holds its lock.
    // Uploads of guest bytes whose hash was taken: the first of an image, and those of an image uploaded before
    // (resent), of which the ones whose bytes hash as the last upload's did.
    std::atomic<u64> image_upload_first_n{}, image_upload_first_bytes{};
    std::atomic<u64> image_upload_resent_n{}, image_upload_resent_bytes{};
    std::atomic<u64> image_upload_same_n{}, image_upload_same_bytes{};
    /// Uploads and refreshes whose bytes are not hashed: the accelerated upload, whose bytes are only in the host's
    /// mapped staging buffer (counted with their bytes), and async decode or unswizzle and MSAA (counted only).
    std::atomic<u64> image_upload_unhashed_n{}, image_upload_unhashed_bytes{};
    std::atomic<u64> image_upload_distinct{};   ///< Distinct images resent in the interval
    /// The image resent most often in the interval `image_upload_top_interval`. Written field by field under the
    /// texture cache lock and read by the report without it: a report may show a mix of two images (statistics only).
    std::atomic<u64> image_upload_top_n{}, image_upload_top_address{}, image_upload_top_bytes{};
    std::atomic<u64> image_upload_top_format{}, image_upload_top_extent{}, image_upload_top_interval{};
    std::atomic<u64> image_upload_interval{};   ///< The report interval (the report advances it)
    /// P8, metric 13: the time of the upload path by step (ResolveStats::UploadStage; ticks) and how many uploads were
    /// timed; the creation path of the image resent most (ResolveStats::CreatePath); the three dearest uploads of the
    /// interval `upload_cost_interval` (ticks of one upload without the diagnostic's hash, guest bytes, format, extent
    /// width | height << 32), written under the texture cache lock and read by the report without it like the
    /// image resent most.
    std::array<std::atomic<u64>, 5> upload_stage_ticks{};
    std::atomic<u64> upload_timed_n{};
    std::atomic<u64> image_upload_top_path{};
    std::array<std::atomic<u64>, 3> upload_cost_ticks{}, upload_cost_bytes{}, upload_cost_format{}, upload_cost_extent{};
    std::atomic<u64> upload_cost_interval{};
    /// D1 (docs/ocarina-walk-design.md 9.2), statistics only: new images of 1 MiB or more of guest bytes made by a
    /// join, by the path that created them ([0] render target in a clear, [1] sampled texture, [2] other), uploaded
    /// from guest memory or not (count and guest bytes).
    /// "Not uploaded" is the covering clear (gpu-contract-inventory.md 7.10.11); P-2a (ocarina-walk-design.md 39,
    /// 41.2) counts apart the uploads skipped because an alias copy of the join writes the whole image.
    std::array<std::atomic<u64>, 3> join_uploaded_n{}, join_uploaded_bytes{}, join_skipped_n{}, join_skipped_bytes{};
    std::array<std::atomic<u64>, 3> join_alias_skipped_n{}, join_alias_skipped_bytes{};
    /// Of those created in a clear and not covered by it: why (ClearCover verdict [0] channel or aspect, [1] layers or
    /// levels, [2] area, [3] the image receives contents) times the kind of format ([0] colour, [1] depth, [2] depth
    /// with stencil or stencil); index reason * 3 + kind.
    std::array<std::atomic<u64>, 12> join_clear_uncovered{};
    /// Of the uploaded ones: those with a join copy, and those with an alias copy that writes the whole image
    /// (texture_cache/alias_cover.h), count and guest bytes. Since P-2a the second is only an upload that is deferred
    /// (asynchronous decode), which the alias copy does not skip.
    std::atomic<u64> join_with_copy_n{}, join_with_copy_bytes{}, join_whole_copy_n{}, join_whole_copy_bytes{};
    /// The address with the most of those creations in the interval `join_top_interval`, and its distinct sizes.
    /// Written field by field under the texture cache lock, read by the report without it (statistics only).
    std::atomic<u64> join_top_interval{}, join_top_address{}, join_top_created{}, join_top_distinct{};
    std::atomic<u64> join_top_min_side{}, join_top_max_side{}, join_top_non_square{}, join_top_saturated{};
    /// D3 (docs/ocarina-walk-design.md 9.3), statistics only: register writes the 3D engine applied
    /// (Maxwell3D::ProcessDirtyRegisters), by origin ([0] direct from the command stream, [1] a macro), and those that
    /// repeat the value the register already held.
    std::array<std::atomic<u64>, 2> register_writes_applied{}, register_writes_repeated{};
    /// docs/speed-round.md V10.3 item 5: the 3D engine's macro writes as the split's front sent them, published by the
    /// front at the end of each macro (Maxwell3D::FrontRunMacro).
    DrawPathStats::MacroCounters macro_writes;
    /// docs/draw-path-plan.md 14.1 (MD-0): the front's simulation of the macro memory reads, published by the front at
    /// the end of each macro (Maxwell3D::FrontRunMacro) only while the line that prints it does.
    MacroReadSim::Counters macro_reads;
    /// docs/draw-path-plan.md 14.3 (MD): the front's mechanism for the macro memory reads (policy macro_memory_reads at
    /// verify or snapshot), published like macro_reads while the line that prints it does. Its mode is zero (drain) while
    /// no mechanism runs, and then the line is not printed.
    MacroReadMd::Counters macro_md;
    /// Policy macro_on_back (video_core/macro_on_back.h): the calls run on the back, their reads and time, the front's
    /// waits for them, escapes and verify. Written by the front and the back while the statistics are on (the totals
    /// of escapes, demotions and differences always); its mode is Off while no front state runs the policy.
    MacroOnBack::Counters macro_on_back;
    /// docs/draw-path-plan.md 13 (GW): the waits for the host GPU off the draw thread by origin (the scheduler's
    /// Wait(tick)) and the guest threads blocked in GPU::Impl::WaitForSyncOperation by guest core and caller. Filled only
    /// while the line that prints them does.
    GpuWaitOrigins::Counters<Core::Hardware::NUM_CPU_CORES> gpu_waits;
    /// docs/draw-path-plan.md 19.1: what the guest threads ask through the JIT's callbacks, by guest core (the last row is
    /// every thread that is not one). Filled whenever statistics are on (the basic level prints it).
    GuestCallbacks::Counters<Core::Hardware::NUM_CPU_CORES> guest_callbacks;
    /// Inventory 7.11.12, item 9: ASTC uploads transcoded to BC on the GPU (and their guest bytes), ASTC uploads
    /// converted on the CPU (synchronous and queued for the asynchronous decode), the peak bytes of the transcode's
    /// temporaries in flight and free in the interval, ASTC images created off the transcode route that asked for it,
    /// by reason ([0] not 2D or depth above 1, [1] a capability the route needs), and the failures to allocate a
    /// temporary. The failures are counted with the statistics off too and never reset (each one also logs).
    std::atomic<u64> astc_gpu_transcodes{}, astc_gpu_transcode_bytes{}, astc_cpu_conversions{};
    std::atomic<u64> astc_temporary_in_flight_peak{}, astc_temporary_free_peak{};
    std::array<std::atomic<u64>, 2> astc_route_refused{};
    std::atomic<u64> astc_transcode_allocation_failures{};
    std::atomic<u64> images_created{}, images_deleted{};
    /// Images deleted by who deleted them (ResolveStats::DeletePath), images created by where they come from
    /// (ResolveStats::Origin), and the texture cache's memory as of its last TickFrame: used, and the two limits of
    /// its garbage collector (P8, metrics 7 and 8).
    std::array<std::atomic<u64>, 9> images_deleted_by{};
    /// V2.1 (docs/speed-round.md): the time of TextureCache::DeleteImage by part (ticks): [0] the channel tables (the
    /// validation stamp over every channel's image_view_ids and the invalidation of its image tables), [1]
    /// RemoveImageViewReferences, [2] the rest of the deletion after the statistics above; and the deletions timed
    /// (those that reach the end of DeleteImage).
    std::array<std::atomic<u64>, 3> image_delete_ticks{};
    std::atomic<u64> image_delete_timed{};
    std::array<std::atomic<u64>, 4> images_created_from{};
    /// Render targets created (docs/gpu-contract-inventory.md 7.10.11, step 1; P8, metric 9). Inside a clear, by
    /// what the cache decided: [0] the clear covers the image and it was created without an upload (and its guest
    /// bytes), [1..3] it does not, by ClearCover::Verdict, [4] it does but the image receives a copy or has an alias.
    /// Outside a clear. And the registered images whose guest range lay whole inside a target of [0], with their
    /// guest bytes: what step 2 would delete (step 1 only counts them).
    std::array<std::atomic<u64>, 5> render_targets_created_in_clear{};
    std::atomic<u64> render_target_covered_bytes{}, render_targets_created_outside_clear{};
    std::atomic<u64> images_inside_covered_target{}, images_inside_covered_target_bytes{};
    /// Of [3] above (area): depth targets the clear would cover but for being larger than the area every bound
    /// target has (docs/gpu-contract-inventory.md 7.10.19, step 3b).
    std::atomic<u64> render_targets_depth_larger_than_area{};
    /// The discard of contained images (7.10.18, step 2; the images are images_deleted_by[7]): their guest bytes,
    /// the discards refused because the record of ranges was full, and the images kept because they are bound as
    /// another render target of the framebuffer being resolved.
    std::atomic<u64> contained_discarded_bytes{}, contained_refused_full{}, contained_kept_bound{};
    /// Reads through the texture cache that touch a discarded range and lose nothing (the alarms are not
    /// statistics: texture_cache/discard_watch.h).
    std::atomic<u64> contained_harmless_reads{};
    /// The superseded target sweep (docs/gpu-contract-inventory.md 7.10.37; the images are images_deleted_by[8]): their
    /// guest bytes; the images it looked at and kept, by SupersededTarget::Reason ([0]: the decision was to delete but
    /// the record of discarded ranges was full); and the superseded images still alive at its last full pass over the
    /// image slots, with their guest bytes (a gauge, stored at the end of each pass; with the statistics on only).
    std::atomic<u64> superseded_deleted_bytes{};
    std::array<std::atomic<u64>, 8> superseded_kept{};
    std::atomic<u64> superseded_alive{}, superseded_alive_bytes{};
    /// The Vulkan allocator (VMA), in bytes, as of the first frame of the report interval: reserved in blocks and
    /// allocated inside them, over every heap and over the device-local heaps (docs/perf-ledger.md 6.2). Zero on a
    /// backend without it.
    std::atomic<u64> allocator_reserved{}, allocator_allocated{};
    std::atomic<u64> allocator_device_local_reserved{}, allocator_device_local_allocated{};
    /// The texture cache's collector (7.10.19, step 3a): its waits for the GPU (one Finish per image it downloads
    /// before deleting), the time inside them, and the images it downloaded.
    std::atomic<u64> collector_gpu_waits{}, collector_gpu_wait_ticks{}, collector_downloads{};
    std::atomic<u64> image_memory_used{}, image_memory_expected{}, image_memory_critical{};
    /// VM-1 (docs/gpu-contract-inventory.md 7.10.43, VM-1-D2 7.10.46; medium level of the textures group): the collector's
    /// passes of the window as units (the images looked at and walked, the cuts by each cap, the images skipped by
    /// reason, the downloads and the clock of each pass); see VideoCommon::CollectorBudget::ReachWindow.
    VideoCommon::CollectorBudget::ReachWindow collector_reach;
    /// VM-0 (7.10.38; medium level of the textures group): the live images and their accounted bytes by class and by age
    /// since the last use, [class * 3 + age] (video_memory_census.h), as of the last census pass (a gauge); the
    /// bytes created and deleted per class in the window; the ticks the last pass took and the passes made.
    std::array<std::atomic<u64>, 4> video_memory_created_bytes{}, video_memory_deleted_bytes{};
    /// VM-0-D3 and D4 (7.10.40, 7.10.42): the sample is taken on request. `requested` counts the report's requests; the
    /// cache's thread publishes the sample whole in `video_memory_sample` (cells, scaled copies, the collector's total and
    /// its source, the stamp, the pass's cost and count), which the report reads as one coherent copy or not at all.
    std::atomic<u64> video_memory_requested{};
    VideoMemoryCensus::SampleBox video_memory_sample;
    /// docs/speed-round.md V4.3 item 6: the heapBudget sum of the same heaps at the last frame (Vulkan texture runtime;
    /// 0 when nothing stored it: another backend, or a driver without VK_EXT_memory_budget).
    std::atomic<u64> image_memory_budget{};
    /// docs/speed-round.md V4.3 items 2 to 4: shader builds by stage, driver compiles and the Vulkan worker's waits for
    /// them (back thread, translation and pipeline workers, Vulkan worker); the `Shader builds:` line.
    ShaderBuildStats::Counters shader_builds;
    /// Guest writes that marked an image as modified by the CPU (TextureCache::WriteMemory), and those that cover
    /// less than 1% of the image's bytes, with the bytes of the images they marked.
    std::atomic<u64> image_marks{}, image_small_marks{}, image_small_mark_bytes{};
    /// Image table entries the resolution found new: read for the first time, or rewritten since the last read.
    std::atomic<u64> image_entry_first{}, image_entry_rewritten{};
    // Sample segments (inventory 7.5.23): what creates a packet, what drains them, and the time inside
    // PrepareCounter at its three callers (PrepareDraw, Clear, DrawTexture).
    // 7.5.32: reports no longer seal. `sample_reports` counts them; the packets come from a synchronization
    // that found a report on the tail (sync), from a tail that reached the report budget (reports_full), from a
    // reset with reports on the tail (reset), from the 256-slice limit (pressure) and from the bank block.
    std::atomic<u64> sample_reports{}, sample_packets_sync{}, sample_packets_reports_full{}, sample_packets_reset{};
    /// Inventory 7.5.47: resets that became a zeroing step of the packet instead of sealing it (sample_packets_reset is
    /// now the resets that sealed because the packet had reached its 256 steps), and resets that found the last step already zero.
    std::atomic<u64> sample_resets_zeroed{}, sample_resets_already_zero{};
    // 7.5-B8: a report whose region crosses, without being identical to, one on the tail seals the tail first.
    std::atomic<u64> sample_packets_overlap{};
    std::atomic<u64> sample_packets_pressure{}, sample_packets_banks{};
    std::atomic<u64> sample_drains_budget{}, sample_drains_after_seal{}, sample_drains_report{};
    std::atomic<u64> sample_drains_banks{};
    std::atomic<u64> sample_prepare{};
    /// query_copy_wait (docs/env-switches.md): the sample copies recorded with the wait bit and without it (last).
    std::atomic<u64> sample_copies_waited{}, sample_copies_unwaited{};
    /// S13c (native-shader-gaps.md S13.28): the one record a one-element buffer-backed descriptor reads for each draw, by
    /// what became of it, and whether its one-element table was rebuilt. cbuf_unbound counts index words read from a
    /// constant buffer that is not bound (they read zero).
    std::atomic<u64> single_record_resolved{}, single_record_excluded{}, single_record_index_undefined{};
    std::atomic<u64> single_record_index_outside{}, single_record_unmapped{}, single_record_handle_limits{};
    std::atomic<u64> single_record_cbuf_unbound{}, single_record_table_reused{}, single_record_table_built{};
    /// S13d (native-shader-gaps.md S13.43 item 2): elements of buffer-backed tables decoded as a null view, by why: a word
    /// past the table, excluded by its tag, a handle past the TIC or TSC table. Counted when a table is decoded, not when a
    /// decoded table is reused.
    std::atomic<u64> table_element_outside{}, table_element_excluded{}, table_element_handle_limits{};
    /// S13.47: records of buffer-backed tables bound as a null view, by why (SelectBufferTextureView), counted each time a
    /// sampled image is made for one (per distinct pair of a compact table, per element otherwise).
    std::atomic<u64> buffer_view_null_integer{}, buffer_view_null_no_handle{}, buffer_view_null_not_depth{};
    std::atomic<u64> buffer_view_null_no_depth_compare{};
    /// Inventory 7.9.11 (E1-C): the same bindings split by side.
    std::atomic<u64> native_ssbo_written_bindings{}, native_ssbo_read_bindings{};
    /// Actual queued spans after the CPU-read filter (before coalescing, repeated requests count again), and guest copies
    /// in PopAsyncBuffers after its live-range intersection. All buffer downloads, not just native SSBOs.
    std::atomic<u64> buffer_download_queued_bytes{}, buffer_download_copied_bytes{};
    /// Native compute commands recorded (not GPU completion); denominator in the same report window.
    std::atomic<u64> native_dispatches{};
    /// docs/native-shader-gaps.md S16.44 (compute_write_order): compute-to-graphics barriers recorded before a render pass
    /// (zero with legacy), indirect dispatches recorded (both modes), and RasterizerVulkan::WaitForIdle calls.
    std::atomic<u64> compute_to_graphics_barriers{}, indirect_dispatches{}, wait_for_idle_calls{};
    std::atomic<u64> gpu_modified_queries{};
    std::atomic<u64> gpu_modified_true{};
    std::atomic<u64> gpu_modified_one_page{}; ///< Queries within one 4 KiB page
    std::atomic<u64> gpu_modified_by_map{};   ///< CQ4: queries the page map answered without the range tree
    std::atomic<u64> drain_ticks{};
    std::atomic<u64> space_ticks{};
    /// docs/critical-path-study.md 10.95 item 3: R's draw spans by bucket (RenderSpans), taken by E's report.
    std::array<std::atomic<u64>, DrawCount> render_spans{};
};
extern Shared shared;

/// docs/gpu-produced-data-plan.md 15.65: the gauges of gpu_list_reads=auto (doubles as bits; S, E, C in ticks).
inline void StoreAutoGauges(double entries_per_epoch, double snapshot_ticks, double entry_ticks, double compose_ticks,
                            double break_even) {
    auto& lists = shared.gpu_lists;
    lists.auto_entries_per_epoch.store(std::bit_cast<u64>(entries_per_epoch), std::memory_order_relaxed);
    lists.auto_snapshot_ticks.store(std::bit_cast<u64>(snapshot_ticks), std::memory_order_relaxed);
    lists.auto_entry_ticks.store(std::bit_cast<u64>(entry_ticks), std::memory_order_relaxed);
    lists.auto_compose_ticks.store(std::bit_cast<u64>(compose_ticks), std::memory_order_relaxed);
    lists.auto_break_even.store(std::bit_cast<u64>(break_even), std::memory_order_relaxed);
}

/// Ticks of Stamp() per microsecond as the last report measured them over its window (the conversion of every tick
/// counter of the report); 0 before the first report of the process (always with the statistics off).
[[nodiscard]] double TicksPerMicrosecond();

/// Whether the NAF-M probes run (the split group at the medium level): the forced waits and the fence thread note
/// themselves. One relaxed load when the statistics are off.
[[nodiscard]] inline bool ForcedWaitSliceProbe() {
    return Probes(BackStatsSelection::Group::Split, BackStatsSelection::Level::Medium);
}

/// Callers of GpuSplit::Drain (the front waits for the back and the back then runs dry).
enum DrainSite : u32 {
    DrainOther,
    DrainBind,             ///< Puller::ProcessBindMethod
    DrainNativeAcquire,    ///< Puller::CanResumeNativeAcquire
    DrainSemaphoreAcquire, ///< Puller semaphore acquire (ProcessSemaphoreTriggerMethod)
    DrainAcquire,          ///< Puller::ProcessSemaphoreAcquire
    DrainMacroMemory,      ///< A front macro reads memory (FIFO DMA)
    DrainFront3D,          ///< Maxwell3D takes its macros to the front
    DrainFrontCompute,     ///< KeplerCompute takes its macros to the front
    DrainSignalSync,       ///< DmaPusher: a command list asks for a sync
    DrainListCut,          ///< GpuSplit::WaitListCut: the back reaches the last cut (gpu-produced-data-plan.md 15.13)
    DrainGpuWrittenList,   ///< DmaPusher: an entry in a page the GPU wrote (15.13 step 5)
    // GpuSplit::WaitUntil for macros the back ran whole (policy macro_on_back): the front waits for the entries before a
    // position only, not for everything sent.
    DrainBackMacroRead,    ///< A front macro reads a register a back-run macro may have written
    DrainBackMacroReplay,  ///< A front write under shadow RAM replay needs the shadow word a back-run macro may have written
    DrainBackMacroCode,    ///< The macro code changed while back-run calls on the old copy were queued
    DrainBackMacroEscape,  ///< A back-run macro wrote outside its analysed set: full drain and copy (Drain)
    DrainBackMacroVerify,  ///< macro_on_back=verify: full drains around a checked call (Drain)
};

/// Who released a semaphore (statistics only).
enum ReleaseSource : u32 {
    ReleaseUnknown,  ///< No release seen at the address (or forgotten by a collision)
    ReleasePuller,   ///< Puller semaphore release or WriteLong trigger
    ReleaseDma,      ///< MaxwellDMA semaphore
    ReleaseQmd,      ///< Native compute QMD release (written when the back runs it)
    ReleaseQmdAdd,   ///< Native compute QMD release that adds at a fence
    Release3D,       ///< Maxwell3D report semaphore
};

/// The last release the back executed at each address (draw thread, which runs the engines; the
/// front reads it only after a drain, while the back is idle).
struct ReleaseNote {
    u64 address{};
    ReleaseSource source{};
};
extern std::array<ReleaseNote, 1024> release_notes;

inline void NoteRelease(u64 gpu_address, ReleaseSource source) {
    // 3.38: read only for the acquire sources of the medium "Split drains by caller" line.
    if (Probes(BackStatsSelection::Group::Split, BackStatsSelection::Level::Medium)) {
        release_notes[(gpu_address >> 2) & (release_notes.size() - 1)] = {gpu_address, source};
    }
}

[[nodiscard]] inline ReleaseSource LastRelease(u64 gpu_address) {
    const ReleaseNote& note = release_notes[(gpu_address >> 2) & (release_notes.size() - 1)];
    return note.address == gpu_address ? note.source : ReleaseUnknown;
}

/// Whether this thread prepares draws (set by PrepareDraw).
inline thread_local bool is_draw_thread{};
/// Whether this thread holds the cache locks for a draw.
inline thread_local bool in_draw_lock{};
/// docs/draw-path-plan.md 11.1: the guest core this thread runs, as core/memory.cpp last saw it before a guest access
/// that may take a cache lock; NUM_CPU_CORES (the default) is a thread that is not a guest core. Own to the thread,
/// written and read only by it; set only while the line that uses it prints (NoteGuestCore).
inline thread_local u32 guest_core{Core::Hardware::NUM_CPU_CORES};
/// Notes the guest core of this thread for LockTimer; `host_thread_id` is System::GetCurrentHostThreadID(), which is
/// at or above NUM_CPU_CORES for a thread that is not a guest core. A load and a branch when the line does not print.
inline void NoteGuestCore(size_t host_thread_id) {
    if (Probes(BackStatsSelection::Group::Held, BackStatsSelection::Level::Full)) {
        guest_core = static_cast<u32>((std::min)(host_thread_id, size_t{Core::Hardware::NUM_CPU_CORES}));
    }
}
/// docs/draw-path-plan.md 19.1: whether the guest callbacks are counted: while their line prints (medium level of the perf
/// group, 3.38). One load and a branch otherwise.
[[nodiscard]] inline bool GuestCallbackProbes() {
    return Probes(BackStatsSelection::Group::Perf, BackStatsSelection::Level::Medium);
}
/// docs/critical-path-study.md 10.110: whether the write page census runs: while its line prints (medium level of the perf
/// group, next to the "Cache locks" line it explains). One load and a branch otherwise.
[[nodiscard]] inline bool WritePageCensusProbes() {
    return Probes(BackStatsSelection::Group::Perf, BackStatsSelection::Level::Medium);
}
/// Counts one JIT callback of the guest core `core` (ArmDynarmic64::m_core_index).
inline void NoteGuestCallback(size_t core, GuestCallbacks::Kind kind, u64 n = 1) {
    if (GuestCallbackProbes()) {
        shared.guest_callbacks.Add(core, kind, n);
    }
}
/// The guest core whose JIT callback is reading memory on this thread, or `no_guest_read` outside one. Own to the thread.
inline constexpr u32 no_guest_read = ~u32{0};
inline thread_local u32 guest_read_core{no_guest_read};
/// Counts a slow-callback read (`reads` = 2 for a 128-bit one) and marks this thread as inside it until the end of the
/// scope, so Memory::HandleRasterizerDownload and GPU::Impl::OnCPURead can count what that read caused and the same
/// calls made by the HLE services (ReadBlock) are not counted as the guest's.
class GuestReadScope {
public:
    GuestReadScope(size_t core, u64 reads) : active{GuestCallbackProbes()} {
        if (active) {
            previous = guest_read_core;
            shared.guest_callbacks.Add(core, GuestCallbacks::Kind::SlowRead, reads);
            guest_read_core = static_cast<u32>((std::min)(core, size_t{Core::Hardware::NUM_CPU_CORES}));
        }
    }
    ~GuestReadScope() {
        if (active) {
            guest_read_core = previous;
        }
    }
    GuestReadScope(const GuestReadScope&) = delete;
    GuestReadScope& operator=(const GuestReadScope&) = delete;

private:
    bool active;
    u32 previous{no_guest_read};
};
/// Memory::HandleRasterizerDownload ran for a read of a GuestReadScope on this thread (a load and a branch otherwise).
inline void NoteGuestCachedRead() {
    if (guest_read_core != no_guest_read) {
        shared.guest_callbacks.Add(guest_read_core, GuestCallbacks::Kind::CachedRead);
    }
}
/// GPU::Impl::OnCPURead found GPU-modified bytes for a read of a GuestReadScope on this thread and flushed them.
inline void NoteGuestGpuModifiedRead() {
    if (guest_read_core != no_guest_read) {
        shared.guest_callbacks.Add(guest_read_core, GuestCallbacks::Kind::GpuModified);
    }
}
/// V10.3 item 4: the origins of the batch MemoryManager::FlushCaching hands to InnerInvalidation on this thread.
inline thread_local u8 flush_batch_origins{};
/// D3: the thread applying 3D register writes is applying a macro's (statistics only; set by MacroWriteScope).
inline thread_local bool applying_macro_write{};
/// D3: the repeats per method of the interval. Written by the thread that applies the writes, read and reset by the
/// report, which runs on the same thread (the draw thread). The front of the split applies writes too, but only while
/// the back is drained (Maxwell3D::Front), which orders those writes before the back's next ones.
inline RegisterWrites::Table register_write_repeats;
/// docs/speed-round.md V10.3 items 5 and 6: the engines the front bound to subchannels (written by the front in
/// DmaPusher::BindSubchannel, read by the back when the ring changes engine; relaxed atomics, statistics only), and the
/// back's ring entries by engine (the draw thread's, reported and reset by Report on it).
inline DrawPathStats::EngineRegistry<64> engine_registry;
inline DrawPathStats::RingByEngine ring_by_engine;
/// V10.3 item 6: the 3D engine's single-word ring entries by method, without what they trigger (draw thread only).
inline DrawPathStats::MethodCosts method_costs;
/// V10.3 item 1: each draw against the last use of its pipeline (draw thread only; each pipeline keeps its snapshot).
inline DrawPathStats::Coherence draw_coherence;
/// DP0 (docs/draw-path-plan.md 7.1): the same draw fields against the last 8 distinct hashes of the pipeline (draw thread
/// only; each pipeline keeps its own list).
inline DrawPathStats::Simulation draw_simulation;

/// docs/unified-memory-plan.md 4.2 (UM-1): which bindings of a draw could be read straight from the game's memory, with
/// the per-page table of writes by command. Draw thread only (the engine thread that applies commands is the same one:
/// Maxwell3D::ProcessCBMultiData); plain integers, no lock. Every writer asks UnifiedMemoryProbes() first.
inline UnifiedMemory::State<> unified_memory;
/// Whether the UM-1 line prints with the selection (the full level of the storage group, as the fast uniform line).
[[nodiscard]] inline bool UnifiedMemoryProbes() {
    return Probes(BackStatsSelection::Group::Storage, BackStatsSelection::Level::Full);
}
/// UM-1: a write by command to [device_addr, device_addr + size) of the game's memory, in the frame the statistics count.
inline void NoteUnifiedMemoryWrite(u64 device_addr, u64 size) {
    if (UnifiedMemoryProbes()) {
        unified_memory.NoteCommandWrite(device_addr, size, shared.frame.load(std::memory_order_relaxed));
    }
}

/// V10.3 item 6: the work a ring entry can set off on the draw thread and that has its own counter (prepared draws,
/// clears, compute, DMA, inline uploads, the method sink), in ticks. Report resets them: a value lower than the last one
/// means a report came in between.
[[nodiscard]] inline u64 TriggeredWork() {
    return draw_thread.prepare + draw_thread.sink_ticks + shared.clear.load(std::memory_order_relaxed) +
           shared.compute.load(std::memory_order_relaxed) + shared.dma.load(std::memory_order_relaxed) +
           shared.inline_upload.load(std::memory_order_relaxed);
}

/// Marks the writes applied in its scope as a macro's, while the D3 line (full level of the engine group) prints.
class MacroWriteScope {
public:
    MacroWriteScope()
        : active{Probes(BackStatsSelection::Group::Engine, BackStatsSelection::Level::Full) && !applying_macro_write} {
        if (active) {
            applying_macro_write = true;
        }
    }
    ~MacroWriteScope() {
        if (active) {
            applying_macro_write = false;
        }
    }
    MacroWriteScope(const MacroWriteScope&) = delete;
    MacroWriteScope& operator=(const MacroWriteScope&) = delete;

private:
    bool active;
};


inline void Add(std::atomic<u64>& counter, u64 value) {
    counter.fetch_add(value, std::memory_order_relaxed);
}

/// D3: one register write applied to the 3D engine, `repeat` when the register already held the value.
inline void NoteRegisterWrite(u32 method, bool repeat) {
    const size_t origin = applying_macro_write ? 1 : 0;
    Add(shared.register_writes_applied[origin], 1);
    if (repeat) {
        Add(shared.register_writes_repeated[origin], 1);
        register_write_repeats.NoteRepeat(method);
    }
}

enum class CopyPath { UploadCmdbuf, InOrderUpload, InOrderOther };

/// Permission to reorder an upload, counted by the callers of CanReorderUpload (only with the statistics on).
inline void NoteReorderPermission(bool can, u64 bytes) {
    Add(can ? shared.reorder_can_n : shared.reorder_cannot_n, 1);
    Add(can ? shared.reorder_can_bytes : shared.reorder_cannot_bytes, bytes);
}

/// The path a CopyBuffer took (only with the statistics on).
inline void NoteCopyPath(CopyPath path, u64 bytes) {
    switch (path) {
    case CopyPath::UploadCmdbuf:
        Add(shared.copy_upload_cmdbuf_n, 1);
        Add(shared.copy_upload_cmdbuf_bytes, bytes);
        break;
    case CopyPath::InOrderUpload:
        Add(shared.copy_in_order_upload_n, 1);
        Add(shared.copy_in_order_upload_bytes, bytes);
        break;
    case CopyPath::InOrderOther:
        Add(shared.copy_in_order_other_n, 1);
        Add(shared.copy_in_order_other_bytes, bytes);
        break;
    }
}

inline void Max(std::atomic<u64>& counter, u64 value) {
    u64 current = counter.load(std::memory_order_relaxed);
    while (value > current &&
           !counter.compare_exchange_weak(current, value, std::memory_order_relaxed)) {
    }
}

/// Counts a batch of (address, size) ranges into `counters` (statistics only; sorts a copy), while the "Invalidation
/// batches" line (full level of the held group) prints.
template <typename Address, typename Size>
void CountInvalidations(InvalidationCounters& counters, std::span<const std::pair<Address, Size>> batch) {
    if (!Probes(BackStatsSelection::Group::Held, BackStatsSelection::Level::Full) || batch.empty()) {
        return;
    }
    static thread_local std::vector<std::pair<u64, u64>> ranges;
    ranges.clear();
    for (const auto& [address, size] : batch) {
        if (size != 0) {
            ranges.emplace_back(static_cast<u64>(address), static_cast<u64>(address) + static_cast<u64>(size));
        }
    }
    std::ranges::sort(ranges);
    u64 merged = 0;
    u64 pages = 0;
    u64 end = 0;
    u64 last_page = ~u64{0};
    for (const auto& [begin, finish] : ranges) {
        if (merged == 0 || begin > end) {
            ++merged;
            end = finish;
        } else {
            end = (std::max)(end, finish);
        }
        for (u64 page = begin >> 12; page <= (finish - 1) >> 12; ++page) {
            if (page != last_page && (last_page == ~u64{0} || page > last_page)) {
                ++pages;
                last_page = page;
            }
        }
    }
    Add(counters.batches, 1);
    Add(counters.ranges, ranges.size());
    Add(counters.merged, merged);
    Add(counters.pages, pages);
}

/// docs/critical-path-study.md 10.95 item 1: where this thread's Mark writes. draw_thread (E's spans) on every thread,
/// including R while it runs a lent draw (E is parked then, render_thread.h LentIdentity); R's own collector while it
/// plays a posted draw (RenderSpans), so E and R never write the same span state.
inline thread_local SpanCollector* span_collector{&draw_thread};

/// Ends the current draw span in `bucket` and starts the next. Only while a line of the spans prints (SpanProbes, 3.38).
inline void Mark(Draw bucket) {
    if (SpanProbes()) {
        SpanCollector& spans = *span_collector;
        const u64 now = Stamp();
        spans.draw[bucket] += now - spans.last;
        spans.last = now;
    }
}

/// The end of a PrepareDraw whose start stamp is not zero: the last span's end while the spans are measured (the last
/// Mark left it in draw_thread.last), one stamp of its own otherwise (3.38: two stamps per draw at the basic level).
[[nodiscard]] inline u64 PrepareEndStamp() {
    return SpanProbes() ? span_collector->last : Stamp();
}

/// docs/critical-path-study.md 10.95 items 2 and 3: the spans of R's half of one posted draw (RasterizerVulkan::PlayDraw),
/// for the scope (on E only when RenderThread::Post runs the packet in place, R not running: still R's half, and serial).
/// While SpanProbes(): points R's span_collector at a collector of its own, stamps the start of the half,
/// and at the end marks the rest as Tail and adds every bucket it touched to shared.render_spans (relaxed), which E's
/// report takes. Cost with SpanProbes() on, per posted draw: two stamps, two thread-local writes and one relaxed
/// fetch_add per touched bucket (a line only R writes and the report exchanges); off: one load and compare of
/// probe_lines.
class RenderSpans {
public:
    RenderSpans() : active{SpanProbes()} {
        if (active) {
            previous = std::exchange(span_collector, &spans);
            spans.last = Stamp();
        }
    }
    ~RenderSpans();
    RenderSpans(const RenderSpans&) = delete;
    RenderSpans& operator=(const RenderSpans&) = delete;

private:
    bool active;
    SpanCollector* previous{};
    SpanCollector spans;
};

inline RenderSpans::~RenderSpans() {
    if (!active) {
        return;
    }
    Mark(Tail); // the half's rest: the dynamic states up to the unlock and the submission after the play
    span_collector = previous;
    for (u32 bucket = 0; bucket < DrawCount; ++bucket) {
        if (spans.draw[bucket] != 0) {
            Add(shared.render_spans[bucket], spans.draw[bucket]);
        }
    }
}

/// Adds the time of a scope to a draw-thread counter: with the statistics on (a counter of a basic line), or with
/// `active` (3.38: Probes of the cheapest line the counter feeds).
class ScopedTime {
public:
    explicit ScopedTime(u64& counter_) : ScopedTime{counter_, Enabled()} {}
    ScopedTime(u64& counter_, bool active) : counter{counter_}, start{active ? Stamp() : 0} {}
    ~ScopedTime() {
        if (start != 0) {
            counter += Stamp() - start;
        }
    }
    ScopedTime(const ScopedTime&) = delete;
    ScopedTime& operator=(const ScopedTime&) = delete;

private:
    u64& counter;
    u64 start;
};

/// Adds the time of a scope to a shared counter (any thread): with the statistics on, or with `active` (see ScopedTime).
class ScopedSharedTime {
public:
    explicit ScopedSharedTime(std::atomic<u64>& counter_) : ScopedSharedTime{counter_, Enabled()} {}
    ScopedSharedTime(std::atomic<u64>& counter_, bool active) : counter{counter_}, start{active ? Stamp() : 0} {}
    ~ScopedSharedTime() {
        if (start != 0) {
            Add(counter, Stamp() - start);
        }
    }
    ScopedSharedTime(const ScopedSharedTime&) = delete;
    ScopedSharedTime& operator=(const ScopedSharedTime&) = delete;

private:
    std::atomic<u64>& counter;
    u64 start;
};

/// D5: one forced fence wait of an unmet native acquire, with what was delivered during it and its time in Stamp ticks
/// (any thread).
inline void NoteAcquireFenceWait(const FenceWaitStats::WaitNote& note, u64 bytes, u64 image_bytes, u64 batches,
                                 u64 ticks) {
    using Kind = FenceWaitStats::WaitNote::Kind;
    switch (note.kind) {
    case Kind::Quiet:
        Add(shared.fence_wait_quiet, 1);
        Add(shared.fence_wait_quiet_ticks, ticks);
        Add(shared.fence_wait_quiet_bytes, bytes);
        Add(shared.fence_wait_quiet_image_bytes, image_bytes);
        Add(shared.fence_wait_quiet_batches, batches);
        break;
    case Kind::Pending:
        Add(shared.fence_wait_pending, 1);
        Add(shared.fence_wait_pending_ticks, ticks);
        Add(shared.fence_wait_pending_bytes, bytes);
        Add(shared.fence_wait_pending_image_bytes, image_bytes);
        Add(shared.fence_wait_pending_batches, batches);
        for (size_t reason = 0; reason < note.reasons.size(); ++reason) {
            if (note.reasons[reason]) {
                Add(shared.fence_wait_reasons[reason], 1);
            }
        }
        break;
    case Kind::Unknown:
        Add(shared.fence_wait_unknown, 1);
        break;
    }
    if (note.coalesced) {
        Add(shared.fence_wait_coalesced, 1);
    }
}

/// Times a cache lock acquisition outside draws: construct before the lock, call Acquired after it. Only while its lines
/// print (LockProbes, 3.38): the medium "Cache locks" line takes `counters`, the full line by guest core `by_core`.
class LockTimer {
public:
    explicit LockTimer(LockCounters& counters_)
        : counters{is_draw_thread ? shared.draw_thread_locks : counters_},
          start{LockProbes() ? Stamp() : 0} {
        // docs/draw-path-plan.md 11.1: also by guest core, only for the two buckets of that line, not for the draw
        // thread (it has its own bucket), and only when the line prints.
        if (start != 0 && !is_draw_thread &&
            Probes(BackStatsSelection::Group::Held, BackStatsSelection::Level::Full)) {
            if (&counters_ == &shared.cpu_write) {
                by_core = &shared.core_locks[guest_core][0];
            } else if (&counters_ == &shared.other_locks) {
                by_core = &shared.core_locks[guest_core][1];
            }
        }
    }
    void Acquired() const {
        if (start != 0) {
            const u64 ticks = Stamp() - start;
            if (Probes(BackStatsSelection::Group::Perf, BackStatsSelection::Level::Medium)) {
                Add(counters.count, 1);
                Add(counters.ticks, ticks);
            }
            if (by_core != nullptr) {
                Add(by_core->count, 1);
                Add(by_core->ticks, ticks);
            }
        }
    }

private:
    LockCounters& counters;
    LockCounters* by_core{};
    u64 start;
};

/// docs/draw-path-plan.md 13 (GW): the line of the waits for the host GPU by origin prints (group held, full level).
[[nodiscard]] inline bool WaitOriginProbes() {
    return Probes(BackStatsSelection::Group::Held, BackStatsSelection::Level::Full);
}

/// The origin of the Scheduler::Wait calls made while a WaitOriginScope lives on this thread; Other when none does. Own
/// to the thread, written and read only by it; set only while the line that uses it prints.
inline thread_local GpuWaitOrigins::Origin wait_origin{GpuWaitOrigins::Origin::Other};

/// Notes the origin of the Scheduler::Wait calls inside its scope (the call sites that name an origin construct one).
/// A load and a branch when the line does not print.
class WaitOriginScope {
public:
    explicit WaitOriginScope(GpuWaitOrigins::Origin origin) : active{WaitOriginProbes()}, previous{wait_origin} {
        if (active) {
            wait_origin = origin;
        }
    }
    ~WaitOriginScope() {
        if (active) {
            wait_origin = previous;
        }
    }
    WaitOriginScope(const WaitOriginScope&) = delete;
    WaitOriginScope& operator=(const WaitOriginScope&) = delete;

private:
    bool active;
    GpuWaitOrigins::Origin previous;
};

/// Times a Scheduler::Wait on a thread that is not the draw thread by the origin noted by the scope above, next to the
/// WaitTimer that keeps the older numbers. Interference: two stamps per wait, only while the line prints.
class OriginWaitTimer {
public:
    OriginWaitTimer() : start{!is_draw_thread && WaitOriginProbes() ? Stamp() : 0}, origin{wait_origin} {}
    ~OriginWaitTimer() {
        if (start != 0) {
            shared.gpu_waits.AddScheduler(origin, Stamp() - start);
        }
    }
    OriginWaitTimer(const OriginWaitTimer&) = delete;
    OriginWaitTimer& operator=(const OriginWaitTimer&) = delete;

private:
    u64 start;
    GpuWaitOrigins::Origin origin;
};

/// docs/draw-path-plan.md 32.186 (native_read_back, the split of a read's wait): the stamps of one guest read's sync
/// operation. Written by the thread that serves it (GPU::Impl::TickWork) and read by the reading thread after
/// WaitForSyncOperation returned (ordered by sync_request_mutex). `host`: the ticks the serving thread waited for the host
/// GPU inside the read's buffer downloads (the Finish of BufferCache::DownloadBufferMemory), through `read_host_ticks`.
struct ReadOpStamps {
    u64 start{};
    u64 end{};
    u64 host{};
};

/// The serving thread's accumulator of host GPU waits for the read whose operation it runs; null otherwise (one test of a
/// pointer per synchronous buffer download).
inline thread_local u64* read_host_ticks{};

/// Whether this thread is inside GPU::Impl::OnCPURead's wait (the read path) and not another caller of
/// WaitForSyncOperation; own to the thread.
inline thread_local bool sync_wait_is_read{};

class SyncReadScope {
public:
    SyncReadScope() : active{WaitOriginProbes()} {
        if (active) {
            sync_wait_is_read = true;
        }
    }
    ~SyncReadScope() {
        if (active) {
            sync_wait_is_read = false;
        }
    }
    SyncReadScope(const SyncReadScope&) = delete;
    SyncReadScope& operator=(const SyncReadScope&) = delete;

private:
    bool active;
};

/// Times the wait of a guest (or any) thread in GPU::Impl::WaitForSyncOperation, by the guest core it last noted
/// (guest_core, as 11.1) and by the caller. Interference: two stamps per wait, only while the line prints.
class SyncWaitTimer {
public:
    SyncWaitTimer() : start{WaitOriginProbes() ? Stamp() : 0}, core{guest_core}, read{sync_wait_is_read} {}
    ~SyncWaitTimer() {
        if (start != 0) {
            shared.gpu_waits.AddSync(core, read ? GpuWaitOrigins::SyncCaller::Read : GpuWaitOrigins::SyncCaller::Other,
                                     Stamp() - start);
        }
    }
    SyncWaitTimer(const SyncWaitTimer&) = delete;
    SyncWaitTimer& operator=(const SyncWaitTimer&) = delete;

private:
    u64 start;
    u32 core;
    bool read;
};

/// docs/draw-path-plan.md 24 (PD-0): the sides probes run only while the "Draw sides" line prints (group perf, full level).
[[nodiscard]] inline bool SidesProbes() {
    return Probes(BackStatsSelection::Group::Perf, BackStatsSelection::Level::Full);
}

/// One ConfigureImpl or ComputePipeline::Configure as seen by the sides tracker: constructed at its start with
/// SidesProbes(), ended (End, or the destructor) before the draw is recorded. Inactive: a branch on a local bool.
class SidesDraw {
public:
    SidesDraw(bool active_, DrawSides::Path path) : active{active_} {
        if (active) {
            DrawSides::tracker.BeginDraw(path, Stamp());
        }
    }
    void End() {
        if (active) {
            active = false;
            DrawSides::tracker.EndDraw(Stamp());
        }
    }
    ~SidesDraw() {
        End();
    }
    SidesDraw(const SidesDraw&) = delete;
    SidesDraw& operator=(const SidesDraw&) = delete;

private:
    bool active;
};

/// Marks the statements run inside it as belonging to `side` (docs/draw-path-plan.md 24); the time since the last change
/// of side is charged to the side that was current. A Mixed scope names its statement for the crossing table.
class SideScope {
public:
    SideScope(bool active_, DrawSides::Side side, DrawSides::Site statement = DrawSides::Site::None)
        : active{active_} {
        if (active) {
            previous = DrawSides::current_side;
            previous_statement = DrawSides::tracker.Statement();
            DrawSides::tracker.SetStatement(statement);
            DrawSides::tracker.Switch(side, Stamp());
        }
    }
    /// Leaves the side before the end of the block (the scopes that cover a stretch of a long function).
    void End() {
        if (active) {
            active = false;
            DrawSides::tracker.Switch(previous, Stamp());
            DrawSides::tracker.SetStatement(previous_statement);
        }
    }
    ~SideScope() {
        End();
    }
    SideScope(const SideScope&) = delete;
    SideScope& operator=(const SideScope&) = delete;

private:
    bool active;
    DrawSides::Side previous{DrawSides::Side::None};
    DrawSides::Site previous_statement{DrawSides::Site::None};
};

/// Constructed right after a draw takes the cache locks, destroyed right before it releases them.
class DrawLockHold {
public:
    DrawLockHold() : start{Enabled() ? Stamp() : 0} {
        in_draw_lock = true;
    }
    /// Ends the Tail span here, so that the next span (Unlock) is the release itself.
    ~DrawLockHold() {
        Mark(Tail);
        in_draw_lock = false;
        if (start != 0) {
            draw_thread.lock_hold += Stamp() - start;
        }
    }
    DrawLockHold(const DrawLockHold&) = delete;
    DrawLockHold& operator=(const DrawLockHold&) = delete;

private:
    u64 start;
};

/// A scheduler wait: construct with the queue state when it begins, Done when it ends.
class WaitTimer {
public:
    WaitTimer(WaitCounters& counters_, u64 queued, bool retained)
        : counters{counters_}, start{Enabled() ? Stamp() : 0} {
        if (start != 0) {
            Add(counters.count, 1);
            Add(counters.queue_sum, queued);
            Max(counters.queue_max, queued);
            if (retained) {
                Add(counters.retained, 1);
            }
        }
    }
    ~WaitTimer() {
        if (start != 0) {
            const u64 ticks = Stamp() - start;
            Add(counters.ticks, ticks);
            if (in_draw_lock) {
                Add(counters.ticks_in_draw_lock, ticks);
            }
        }
    }
    WaitTimer(const WaitTimer&) = delete;
    WaitTimer& operator=(const WaitTimer&) = delete;

private:
    WaitCounters& counters;
    u64 start;
};

/// Where the report reads the device's video memory: `query` fills the bytes used and the budget and says whether it
/// could (RendererBase::QueryVideoMemory, one read-only driver query, no lock); null means no source (the `Video memory`
/// line then says "not available"). Called once per report, from the draw thread, only when that line prints.
using VideoMemoryQuery = bool (*)(void* context, u64& used, u64& budget);

/// Where the report takes the write page census of the buffer cache (RasterizerVulkan). `take` fills the summary of the
/// period and the number of batches (epochs) it had, and empties the census for the next one; it runs under the buffer
/// cache lock of its owner, which the writers of the census hold too. The object is owned by the rasterizer, registered at
/// its construction and unregistered (null) before it goes; the report asks for it only while its line prints.
struct WriteCensusSource {
    bool (*take)(void* context, WritePageCensus::Summary& summary, u64& batches) = nullptr;
    void* context = nullptr;
};
void SetWriteCensusSource(const WriteCensusSource* source);

/// EDEN_LOCK_HOLD_CENSUS=1 (docs/critical-path-study.md 10.125 P3, measurement counter): called once per windowed report
/// with its length in seconds, after the header; it logs its own line and empties its counters. Null (the default): the
/// report is unchanged.
void SetLockHoldCensusReport(void (*report)(double seconds));

/// Logs and resets the counters every 4 s (draw thread only).
void Report(VideoMemoryQuery query = nullptr, void* context = nullptr);
/// V4.3 (docs/speed-round.md): where a shader build measure ends, from the thread that measured it; `line` is what
/// ShaderBuildStats returned (empty: nothing to say).
void ShaderBuildDone(const std::optional<std::string>& line);
/// A new game in the same process starts a new report window (Smell-D19). Only while no producer runs.
void BeginSession();

/// Whether a log line of `group` and `level` outside the report prints with the selection of the process (a line without
/// an alarm). Read where such a line is made, never on a per-draw path (docs/back-thread-split-plan.md 3.29).
[[nodiscard]] bool LinePrints(BackStatsSelection::Group group, BackStatsSelection::Level level);

/// The selection of the process as one phrase ("off", "basic", "full +storage +verify"), for a display read at its own
/// rate (the performance overlay); BackStatsSelection::Describe.
[[nodiscard]] std::string SelectionDescription();

/// Calls Report every so many draws (draw thread only).
inline void MaybeReport(VideoMemoryQuery query = nullptr, void* context = nullptr) {
    if (Enabled() && (++draw_thread.report_check & 255) == 0) {
        Report(query, context);
    }
}

} // namespace VideoCommon::BackStats

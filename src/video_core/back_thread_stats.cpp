// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdlib>
#include <string>
#include <tuple>
#include <utility>
#include <string_view>

#include <fmt/format.h>

#include "common/log_budget.h"
#include "common/logging.h"
#include "common/thread_budget.h"
#include "common/thread_budget_view.h"
#include "core/gpu_dirty_memory_manager.h"
#include "core/policy_registry.h"
#include "video_core/back_stats_selection.h"
#include "video_core/back_thread_stats.h"
#include "video_core/buffer_commands.h"
#include "video_core/e2_samples_budget.h"
#include "video_core/render_thread.h"
#include "video_core/render_pages.h"
#include "video_core/render_view.h"
#include "video_core/submit_in_packet.h"
#include "video_core/front_wake.h"
#include "video_core/engines/front_release_notes.h"
#include "video_core/buffer_cache/binding_memo.h"
#include "video_core/health.h"
#include "video_core/mesh_stats.h"
#include "video_core/quiet_pages.h"
#include "video_core/texture_cache/alias_cover.h"
#include "video_core/texture_cache/collector_budget.h"
#include "video_core/buffer_cache/storage_buffer_size.h"
#include "video_core/list_diag.h"
#include "video_core/texture_cache/resolve_stats.h"
#include "video_core/texture_cache/discard_watch.h"
#include "video_core/texture_cache/video_memory_census.h"

namespace VideoCommon::BackStats {

namespace {

BackStatsSelection::Selection ReadSelection() {
    const char* const value = std::getenv("EDEN_BACK_THREAD_STATS");
    // Core::StatsEnvEnabled is the one definition of "the statistics are on" (also the counter of the dirty guard).
    return BackStatsSelection::FromVariable(value, Core::StatsEnvEnabled(value));
}

// The level, groups and verification asked (docs/back-thread-split-plan.md 3.29), read once with the process like
// `mode`, before it. Read by Report, BeginSession and LinePrints, never on a per-draw path. Not const only because the
// back-stats harness, which includes this file, sets it to run the real report at each level; nothing else writes it.
BackStatsSelection::Selection selection = ReadSelection();

u64 Take(std::atomic<u64>& counter) {
    return counter.exchange(0, std::memory_order_relaxed);
}

/// The rasterizer's write page census (WriteCensusSource), set at its construction and cleared before it is destroyed;
/// the report reads it. Atomic only so that the pointer itself is never torn: the owner outlives every report.
std::atomic<const WriteCensusSource*> write_census_source{};
/// EDEN_LOCK_HOLD_CENSUS=1 (SetLockHoldCensusReport): null unless that measurement counter is on.
std::atomic<void (*)(double)> lock_hold_census_report{};

std::chrono::steady_clock::time_point window_time{};
u64 window_stamp{};
u64 report_number{}; ///< windowed reports of this session, for the header line
// VM-0-D3 (7.10.40), read and written by the report only: the request number it made last report (the sample it expects
// now) and the totals of the last sample it read, for the change between samples.
u64 census_expected{};
u64 census_prev_seq{}, census_prev_total{}, census_prev_collector{};
/// The tick rate the last windowed report measured (TicksPerMicrosecond); 0 before the first one.
std::atomic<double> last_ticks_per_us{0.0};
/// docs/back-thread-split-plan.md 3.38: the report's own reader of the thread budget (the "Threads:" line), apart from the
/// overlay's, so that neither moves the other's window. Draw thread only, like the report.
Common::ThreadBudget::Reader thread_reader;

constexpr std::array<const char*, DrawCount> DRAW_NAMES{
    "flush work",     "flush caching", "pipeline",      "query prepare",  "lock wait",      "post entry",     "capture handles", "setup",
    "storage bind",   "handles",       "resolve",       "bind stage",     "buffers",
    "stage buffers",  "push images",   "side join",     "post configure", "desc compare",  "desc allocate",
    "desc write",     "desc assign",   "desc record",   "dynamic states", "queries",
    "draw func",      "flush storage", "tail",          "unlock",         "tick work",
};
// L4-D13 (docs/draw-path-plan.md 32.57): a bucket without its name would hand fmt a null pointer.
static_assert(std::ranges::none_of(DRAW_NAMES, [](const char* name) { return name == nullptr; }));

constexpr std::array<const char*, 16> DRAIN_NAMES{
    "other",   "bind",     "native acquire", "semaphore acquire", "acquire",
    "macro memory", "front 3D", "front compute", "signal sync", "list cut", "gpu-written list",
    "back macro register read", "back macro replay write", "back macro code change", "back macro escape",
    "back macro verify",
};
static_assert(DRAIN_NAMES.size() == std::tuple_size_v<decltype(VideoCommon::BackStats::Shared::drain_sites)>);

} // Anonymous namespace

extern const int mode = BackStatsSelection::Mode(selection);
std::uint64_t probe_lines = BackStatsSelection::ProbeBits(selection);
DrawThread draw_thread;
std::array<ReleaseNote, 1024> release_notes{};
Shared shared;

double TicksPerMicrosecond() {
    return last_ticks_per_us.load(std::memory_order_relaxed);
}

void SetWriteCensusSource(const WriteCensusSource* source) {
    write_census_source.store(source, std::memory_order_release);
}

void SetLockHoldCensusReport(void (*report)(double seconds)) {
    lock_hold_census_report.store(report, std::memory_order_release);
}

void BeginSession() {
    // Smell-D19: the next report opens a new window instead of dividing by the time since the previous game. Called by
    // System before any producer of the game exists (core.cpp, with the ListDiag session), so nothing reads these now.
    window_time = {};
    window_stamp = 0;
    draw_thread = DrawThread{};
    report_number = 0;
    census_expected = 0;
    census_prev_seq = census_prev_total = census_prev_collector = 0;
    shared.video_memory_requested.store(0, std::memory_order_relaxed);
    shared.video_memory_sample.Reset();
    // Smell-D4: every LogBudget starts again with this game.
    Common::BeginLogSession();
    // docs/gpu-produced-data-plan.md 15.25 item 7 (CL-D5): the indicators of the GPU-written command lists are levels,
    // not counts the report takes: the new game starts with none (its buffer cache is new).
    shared.gpu_lists.known_pages.store(0, std::memory_order_relaxed);
    shared.gpu_lists.word_intervals.store(0, std::memory_order_relaxed);
    shared.gpu_lists.ht_pages.store(0, std::memory_order_relaxed); // HT1: the pages of the old game's tables
    shared.gpu_lists.ht_disagree_total.store(0, std::memory_order_relaxed); // HT2: the new game's cache is new
    // 15.65: the gauges of gpu_list_reads=auto belong to the old game's decider.
    StoreAutoGauges(0.0, 0.0, 0.0, 0.0, 0.0);
    // R5 (docs/architecture-plan.md 12.6.6): the health signs of the [Health] block start again with it too.
    VideoCommon::BeginHealthSession();
    // docs/back-thread-split-plan.md 3.29: what the report of this game prints, at its start (the variable is read before
    // the log exists, so it is said here); a part not recognised is an error, not a silent default (AGENTS.md 5.1).
    if (selection.on) {
        LOG_INFO(Render_Vulkan, "Statistics on: EDEN_BACK_THREAD_STATS={}; level {}; groups {}; verify {}",
                 selection.value, BackStatsSelection::LevelName(selection.level),
                 BackStatsSelection::GroupList(selection), selection.verify ? "on" : "off");
        if (!selection.unknown.empty()) {
            std::string parts;
            for (const std::string& part : selection.unknown) {
                parts += parts.empty() ? "" : ", ";
                parts += "'" + part + "'";
            }
            LOG_ERROR(Render_Vulkan,
                      "EDEN_BACK_THREAD_STATS={}: parts not recognised, ignored: {}; the statistics stay on with the "
                      "rest; valid parts: {}",
                      selection.value, parts, BackStatsSelection::ValidParts());
        }
    }
    // 3.38: the "Threads:" line reads the spin the GPU threads stamp at the edges of their waits; those edges run while
    // the statistics are on, as while the overlay shows its rows. The game's first report starts the reader's window.
    Common::ThreadBudget::SetReportWanted(selection.on);
    Common::ThreadBudget::Reset(thread_reader);
    // V4.3 (docs/speed-round.md): the shader build totals and the per-session budget of [Shaders] slow lines.
    shared.shader_builds.Reset();
    // V10.3 (docs/speed-round.md) items 5 and 6: the engines of the last game and its ring counts.
    engine_registry.Reset();
    ring_by_engine = {};
    method_costs.Reset();
    // V10.3 item 1: nothing of the last game is compared (its pipelines are gone).
    draw_coherence.Reset();
    draw_simulation.Reset();
    // UM-1: the page table and the counters of the last game.
    unified_memory.Reset();
}

void ShaderBuildDone(const std::optional<std::string>& line) {
    // V4.3 item 3: a build, driver compile or wait above 50 ms, at most 200 per session (the limit is the atomic claim in
    // ShaderBuildStats::Record). Printed from the thread that measured it (back thread, translation or pipeline worker,
    // Vulkan worker), at its end: tools/perf-report places it against the frames by the log time.
    if (line) {
        LOG_INFO(Render_Vulkan, "{}", *line);
    }
}

std::string SelectionDescription() {
    return BackStatsSelection::Describe(selection);
}

bool LinePrints(BackStatsSelection::Group group, BackStatsSelection::Level level) {
    return BackStatsSelection::Prints(selection, group, level, false);
}

namespace {
/// Evaluates the arguments of a log line that is not emitted (see STATS_LINE below).
template <typename... Args>
void DiscardLogLine(Args&&...) {}
} // Anonymous namespace

// Stats-B1 (docs/back-thread-split-plan.md 3.25): the body of the report also serves as the drain of the first report of a
// session. Every line of it is a STATS_LINE, which evaluates every argument (the Take calls are among them) in the drain,
// so the drain walks exactly the counters the report reads and no second list of them exists.
// Levels (3.29): each line declares here its group, its level and its alarm (`false` for a line without one); it writes
// only when the selection asks for it (BackStatsSelection::Prints). The alarm is evaluated only when the report writes,
// and has no effects.
// 3.38: a line that does not write is not formatted either: its arguments are not evaluated. Its counters are not
// collected at this selection (every probe asks Probes with the group and level of the cheapest line it feeds, the same
// question Prints answers without the alarm), so nothing is left behind; a counter that a probe of a cheaper line or an
// alarm feeds is taken before the line, outside its arguments, every window.
#define STATS_LINE(group, level, alarm, ...)                                                                           \
    do {                                                                                                               \
        if (!emit) {                                                                                                   \
            DiscardLogLine(__VA_ARGS__); /* the drain */                                                               \
        } else if (BackStatsSelection::Prints(selection, BackStatsSelection::Group::group,                             \
                                              BackStatsSelection::Level::level, (alarm))) {                            \
            ::Common::Log::FmtLogMessage(::Common::Log::Class::Render_Vulkan, ::Common::Log::Level::Info, __FILE__,    \
                                         __LINE__, __func__, __VA_ARGS__);                                             \
        }                                                                                                              \
    } while (false)
// 3.38: a line with an alarm whose other fields are measured only at its own level or group: below them, the alarm writes
// this short form instead, with the alarm's fields only (nothing else of the line was collected; never zeros for it).
#define STATS_ALARM_ONLY(alarm, ...)                                                                                   \
    do {                                                                                                               \
        if (emit && (alarm)) {                                                                                         \
            ::Common::Log::FmtLogMessage(::Common::Log::Class::Render_Vulkan, ::Common::Log::Level::Info, __FILE__,    \
                                         __LINE__, __func__, __VA_ARGS__);                                             \
        }                                                                                                              \
    } while (false)

// Named Report so that the log lines keep the function name they always had. `drain`: the first report of the session,
// for which no window exists yet: nothing is emitted, the window and draw_thread are not touched, the divisors have a
// fixed value and every result is discarded.
/// docs/draw-path-plan.md 20.1: the counters of the Quiet invalidations line and the map's own (it takes its counters even
/// when the line does not write, like every line above).
static DrawShortcuts::QuietTotals TakeQuietTotals() {
    DrawShortcuts::QuietTotals totals = DrawShortcuts::TakeQuiet(shared.quiet_invalidations);
    if (QuietPages* const pages = SessionQuietPages()) {
        const QuietPages::Stats taken = pages->Take();
        totals.bits_on = true;
        totals.bits_set = taken.bits_set;
        totals.bits_cleared = taken.bits_cleared;
        totals.epoch_conflicts = taken.conflicts;
    }
    return totals;
}

static void Report(bool drain, std::chrono::steady_clock::time_point now_time, u64 now_stamp,
                   VideoMemoryQuery video_memory_query, void* video_memory_context) {
    const bool emit = !drain;
    const double seconds = drain ? 1.0 : std::chrono::duration<double>(now_time - window_time).count();
    const double wall_ticks = drain ? 1.0 : static_cast<double>(now_stamp - window_stamp);
    const double ticks_per_us = drain ? 1.0 : wall_ticks / (seconds * 1e6);

    DrawThread d = drain ? DrawThread{} : draw_thread;
    if (!drain) {
        ++report_number;
        last_ticks_per_us.store(ticks_per_us, std::memory_order_relaxed);
        window_time = now_time;
        window_stamp = now_stamp;
        draw_thread = DrawThread{};
        draw_thread.last = d.last;
        draw_thread.report_check = d.report_check;
        draw_thread.draw_serial = d.draw_serial;
        draw_thread.last_compute_serial = d.last_compute_serial;
    }

    // Percentages of the wall time (100% = one core busy), and per-second rates.
    const auto pct = [wall_ticks](u64 ticks) { return static_cast<double>(ticks) * 100.0 / wall_ticks; };
    const auto per_s = [seconds](u64 value) { return static_cast<double>(value) / seconds; };
    const auto us_per_s = [seconds, ticks_per_us](u64 ticks) {
        return static_cast<double>(ticks) / ticks_per_us / seconds;
    };
    const auto avg = [](u64 sum, u64 count) {
        return count != 0 ? static_cast<double>(sum) / static_cast<double>(count) : 0.0;
    };
    // 3.38: whether the full form of a line is formatted (always in the drain, which takes every counter).
    const auto full_form = [&](BackStatsSelection::Group group, BackStatsSelection::Level level) {
        return !emit || BackStatsSelection::Prints(selection, group, level, false);
    };
    // Said in a line whose rest is not collected at this selection (3.38).
    constexpr const char* NOT_MEASURED = "the rest of the line is not measured at this level: n/a";

    // The first line of every windowed report, at every level: it delimits the block (tools/perf-report), says the level
    // even in a loose piece of the log and carries the real length of the window.
    STATS_LINE(Ungrouped, Basic, false, "Statistics report #{}: window {:.1f} s; level {}; groups {}", report_number, seconds,
               BackStatsSelection::LevelName(selection.level), BackStatsSelection::GroupList(selection));
    if (const auto census = lock_hold_census_report.load(std::memory_order_acquire); census != nullptr && emit) {
        census(seconds); // 10.125 P3: its own [LockHoldCensus] line, right after the header
    }
    // 3.38: the full level (or a group asked at it) also changes what the emulator does, not only what it measures; said
    // once per report, right after the header, while any such probe runs (the conditions are those of the call sites:
    // RasterizerVulkan's posted draw facts).
    {
        using G = BackStatsSelection::Group;
        constexpr auto Full = BackStatsSelection::Level::Full;
        const bool not_posted = SidesProbes() || Probes(G::Descriptors, Full) || Probes(G::Textures, Full);
        if (not_posted) {
            std::string changes;
            const auto add = [&changes](bool on, const char* text) {
                if (on) {
                    changes += changes.empty() ? "" : "; ";
                    changes += text;
                }
            };
            add(not_posted, "with render_thread=on, draws are prepared on the back instead of being posted");
            STATS_LINE(Ungrouped, Basic, false, "Statistics change the run at this level: {}", changes);
        }
    }
    STATS_LINE(Upload, Full, false, "Download staging: {:.0f} non-coherent invalidations/s",
             per_s(Take(shared.download_invalidations)));

    u64 marked{};
    for (u32 bucket = 0; bucket < DrawCount; ++bucket) {
        marked += d.draw[bucket];
    }
    // 3.38: the spans are measured only while their medium line (or the full texture split) prints (SpanProbes).
    const bool spans_measured = SpanProbes();
    // docs/critical-path-study.md 10.95 item 4: E's spans and R's (the posted halves, RenderSpans), with the same names.
    // Taken every window, like the other Shared counters.
    std::array<u64, DrawCount> render_spans{};
    for (u32 bucket = 0; bucket < DrawCount; ++bucket) {
        render_spans[bucket] = Take(shared.render_spans[bucket]);
    }
    const auto spans = [&] {
        std::string text{"on E: "};
        for (u32 bucket = 0; bucket < DrawCount; ++bucket) {
            text += fmt::format("{}{} {:.1f}%", bucket != 0 ? ", " : "", DRAW_NAMES[bucket], pct(d.draw[bucket]));
        }
        text += "; on R: ";
        for (u32 bucket = 0; bucket < DrawCount; ++bucket) {
            text += fmt::format("{}{} {:.1f}%", bucket != 0 ? ", " : "", DRAW_NAMES[bucket], pct(render_spans[bucket]));
        }
        return text;
    };
    const u64 busy = d.back_loop ? d.back_busy : 0;
    const u64 composite = Take(shared.composite);
    const u64 clear = Take(shared.clear);
    const u64 compute = Take(shared.compute);
    const u64 dma = Take(shared.dma);
    const u64 inline_upload = Take(shared.inline_upload);
    // DMA and inline uploads run inside engine methods, outside PrepareDraw: subtracted too.
    const u64 known = d.prepare + composite + clear + compute + dma + inline_upload;
    STATS_LINE(Perf, Basic, false,
             "Back thread: {:.0f} draws/s; busy {}; prepare draw {:.1f}% ({:.2f} us/draw, spans "
             "{}), composite {:.1f}%, clear {:.1f}%, compute {:.1f}%, dma {:.1f}%, inline "
             "upload {:.1f}%, other busy (outside the lent draws) {}; draw lock held {:.1f}%",
             per_s(d.draws),
             d.back_loop ? fmt::format("{:.1f}% (idle {:.1f}%)", pct(d.back_busy), pct(d.back_idle))
                         : std::string{"n/a (split off)"},
             pct(d.prepare), d.draws != 0 ? static_cast<double>(d.prepare) / ticks_per_us / static_cast<double>(d.draws) : 0.0,
             spans_measured ? fmt::format("{:.1f}%", pct(marked)) : std::string{"n/a"}, pct(composite), pct(clear),
             pct(compute), pct(dma), pct(inline_upload),
             d.back_loop ? fmt::format("{:.1f}%", busy > known ? pct(busy - known) : 0.0)
                         : std::string{"n/a"},
             pct(d.lock_hold));
    // 3.38: how busy each thread that sets the frame rate was over the window, from the thread budget (one reading per
    // report, with the report's own reader; docs/measurement.md 2.1). The drain takes the reader's baselines.
    STATS_LINE(Perf, Basic, false, "{}",
               Common::ThreadBudgetView::ReportLine(Common::ThreadBudget::Take(thread_reader)));
    STATS_LINE(Work, Medium, WorkOutcomes::Alarm(d.work_outcomes), "{}", WorkOutcomes::Report(d.work_outcomes, seconds));
    // 3.38: the front's draw.end not sent (C-2) is counted at the medium level only; below it the alarm says its field.
    if (full_form(BackStatsSelection::Group::Work, BackStatsSelection::Level::Medium)) {
        STATS_LINE(Work, Medium, false, "{}",
                   DrawEndOutcomes::Report(d.draw_end, Take(shared.draw_end_not_sent), seconds));
    } else {
        STATS_ALARM_ONLY(DrawEndOutcomes::Alarm(d.draw_end), "Draw ends (D4): execution failed {:.0f}/s (alarm; {})",
                         per_s(d.draw_end.ends[static_cast<size_t>(DrawEndOutcomes::Outcome::ExecutionFailed)]),
                         NOT_MEASURED);
    }
    // Inventory 7.8: both are guards (Composite off the TickWork thread, and before any TickWork); zero in every report
    // of the runs read (3.30), so a window with either prints the line at every level.
    const u64 composite_off_owner = Take(shared.composite_off_owner);
    const u64 composite_no_owner = Take(shared.composite_no_owner);
    STATS_LINE(Split, Full, composite_off_owner != 0 || composite_no_owner != 0,
               "Composite off-owner: {} (before any TickWork: {})", composite_off_owner, composite_no_owner);
    STATS_LINE(Perf, Medium, false, "Back thread draw spans (% of wall time): {}", spans());
    // V10.3 item 3 (docs/speed-round.md): three of those spans split by whether the draw had a compact table. E's spans
    // only (10.95 item 4): R's half does not measure it, and with this line's probe on draws are not posted anyway.
    STATS_LINE(Textures, Full, false, "{}", DrawPathStats::FormatTableSplit(d.table_split, ticks_per_us, seconds));
    // docs/draw-path-plan.md 24 (PD-0): whether the draw splits into a texture side and a buffer side. The tracker is the draw
    // thread's own; taken every window, like the counters above. Interference with the line on: a time stamp at each change of
    // side and a load and compare in each probe (draw_sides.h).
    STATS_LINE(Perf, Full, false, "{}", DrawSides::FormatLine(DrawSides::tracker.Take(), ticks_per_us, seconds));
    // docs/draw-path-plan.md 29 (PD-2 E1): the buffer side's packets. The counters are the back thread's own (the buffer cache
    // runtime's stager), taken every window; printed at every level while the runtime stages (render_thread=on).
    if (const BufferCommands::Stats commands = BufferCommands::stats.Take();
        commands.mode != BufferCommands::Mode::Direct) {
        STATS_LINE(Perf, Basic, false, "{}", BufferCommands::FormatLine(commands, seconds));
    }
    // docs/draw-path-plan.md 29 (PD-2 E2, render_thread): the render thread and the hop of each lent draw. Relaxed counters
    // of both threads, taken every window; printed at every level while the render thread runs. Its owner checks are process
    // totals: any at all is the alarm.
    if (const RenderThread::Counters::Snapshot render = RenderThread::stats.Take();
        render.mode != RenderThread::Mode::Off) {
        const RenderView::CheckSnapshot view = RenderView::checks.Take();
        const bool view_alarm = view.word_diffs + view.flag_diffs + view.behind_at_entry + view.out_of_range +
                                    view.handle_misses + view.handle_diffs + view.e_wait_holding_lock +
                                    view.payload_fence_unhanded !=
                                0; // the last: 10.129 Q1, a fence report's decision the signal did not take
        // E4 (render_thread=on): posted and lent draws, the stream-write guard and the declared read-ahead leftover.
        const std::uint64_t guard_catch_ups = RenderPages::counters.guard_catch_ups.exchange(0, std::memory_order_relaxed);
        const std::uint64_t run_ahead_writes =
            RenderPages::counters.run_ahead_writes.exchange(0, std::memory_order_relaxed);
        // L4-1: a samples seal on R other than a crossing breaks the budget's contract (must be 0): the line's alarm.
        // docs/critical-path-study.md 10.37.2: with e2_samples_budget=e2-2 in effect, full, slices and reset were paid.
        const bool seals_paid = E2SamplesBudget::seals_paid.load(std::memory_order_relaxed);
        bool seal_alarm = false;
        for (std::size_t i = 0; i < static_cast<std::size_t>(RenderView::SealCause::Count); ++i) {
            seal_alarm = seal_alarm ||
                         (RenderView::SealOnRenderIsDefect(static_cast<RenderView::SealCause>(i), false, seals_paid) &&
                          view.samples_seals_posted[i] != 0);
        }
        // docs/critical-path-study.md 10.40: E's zpass bit against R's register (must be 0) is an alarm of the line too.
        const E2SamplesBudget::Snapshot e2_samples = E2SamplesBudget::counters.Take();
        // docs/critical-path-study.md 10.129 N1: verify's disagreements (must be 0) are an alarm of the line too.
        const RenderThread::CutWaitCounters::Snapshot cut_wait = RenderThread::cut_counters.Take();
        STATS_LINE(Perf, Basic,
                   render.OwnerProblems() != 0 || view_alarm || seal_alarm || e2_samples.divergences != 0 ||
                       cut_wait.disagree != 0,
                   "{}{}{}{}{}{}{}{}{}",
                   RenderThread::FormatLine(render, RenderThread::RingCapacity, ticks_per_us, seconds),
                   render.mode == RenderThread::Mode::On
                       ? RenderView::FormatPosting(view, guard_catch_ups, run_ahead_writes,
                                                   RenderPages::counters.read_ahead.load(std::memory_order_relaxed),
                                                   RenderPages::counters.pool_unmapped.load(std::memory_order_relaxed),
                                                   RenderPages::counters.pool_evicted.load(std::memory_order_relaxed),
                                                   seconds, ticks_per_us)
                       : std::string{},
                   RenderView::FormatAcr(view, seconds, render.mode == RenderThread::Mode::On),
                   RenderView::FormatWaits(view, seconds, ticks_per_us, render.mode == RenderThread::Mode::On),
                   RenderView::FormatSamplesSeals(view, seconds, render.mode == RenderThread::Mode::On, seals_paid),
                   RenderView::FormatMacroQueryReads(view, seconds, Core::Policy::Session().macro_query_reads_stale,
                                                     render.mode == RenderThread::Mode::On),
                   // docs/critical-path-study.md 10.125 P1: empty with both policies off.
                   RenderView::FormatQueryFlush(
                       view, seconds, Core::Policy::Session().exact_query_flush == Core::Policy::ExactQueryFlush::On,
                       Core::Policy::Session().exact_query_flush == Core::Policy::ExactQueryFlush::Verify,
                       static_cast<RenderView::PayloadOnEngineMode>(Core::Policy::Session().payload_query_on_engine),
                       render.mode == RenderThread::Mode::On,
                       Core::Policy::Session().coalesced_signal_wait == Core::Policy::CoalescedSignalWait::None),
                   // docs/critical-path-study.md 10.37.2: empty with e2_samples_budget=off.
                   E2SamplesBudget::FormatLine(
                       e2_samples, seconds,
                       static_cast<E2SamplesBudget::Mode>(Core::Policy::Session().e2_samples_budget),
                       render.mode == RenderThread::Mode::On, seals_paid),
                   // docs/critical-path-study.md 10.129 N1: empty with list_cut_render_wait=all.
                   RenderThread::FormatCutWait(
                       cut_wait, static_cast<RenderThread::CutRenderWait>(Core::Policy::Session().list_cut_render_wait),
                       seconds));
        // docs/critical-path-study.md 10.153 U4: render_marks, with the render thread on. Printed at every level while the
        // policy is not sticky, and under sticky while reports feed the active index with exact_query_flush off (the cost
        // U4-B2 asks for); verify's disagree, shadow_read_ahead and uncovered (each must be 0) are the line's alarm.
        if (const RenderMarks::Snapshot render_marks = RenderMarks::Take(); render.mode == RenderThread::Mode::On) {
            const auto marks_mode = static_cast<RenderMarks::Mode>(Core::Policy::Session().render_marks);
            if (marks_mode != RenderMarks::Mode::Sticky || render_marks.report_feeds != 0) {
                STATS_LINE(Perf, Basic, render_marks.Alarm(), "{}",
                           RenderMarks::FormatLine(render_marks, marks_mode, seconds));
            }
        }
    }

    // docs/critical-path-study.md 10.129 N2: printed at every level while list_cut_target is not sync (with or without the
    // render thread); verify's disagreements (must be 0) are the line's alarm. Taken every window.
    if (const RenderThread::CutTargetCounters::Snapshot cut_target = RenderThread::cut_target_counters.Take();
        Core::Policy::Session().list_cut_target != Core::Policy::ListCutTarget::Sync) {
        STATS_LINE(Perf, Basic, cut_target.disagree != 0, "{}",
                   RenderThread::FormatCutTarget(
                       cut_target, static_cast<RenderThread::CutTarget>(Core::Policy::Session().list_cut_target), seconds));
    }

    // docs/critical-path-study.md 10.129 B1: printed at every level while posted_blit is not off (inactive without the
    // render thread: zeros, said at start as [PostedBlit]); a copy declined on the render thread and verify's
    // disagreement (both must be 0) are the line's alarm. Taken every window.
    if (const RenderView::PostedBlitCounters::Snapshot blit = RenderView::posted_blit_counters.Take();
        Core::Policy::Session().posted_blit != Core::Policy::PostedBlit::Off) {
        STATS_LINE(Perf, Basic, blit.play_failed != 0 || blit.disagree != 0, "{}",
                   RenderView::FormatPostedBlit(
                       blit, static_cast<RenderView::PostedBlitMode>(Core::Policy::Session().posted_blit), seconds));
    }

    // docs/critical-path-study.md 10.129 W1: printed at every level while wfi_guest_sync is not refuse (inactive without the
    // render thread: zeros, said at start as [WfiGuestSync]); verify's disagreement (must be 0) is the line's alarm. Taken
    // every window.
    if (const RenderView::WfiGuestSyncCounters::Snapshot guest = RenderView::wfi_guest_sync_counters.Take();
        Core::Policy::Session().wfi_guest_sync != Core::Policy::WfiGuestSync::Refuse) {
        STATS_LINE(Perf, Basic, guest.disagree != 0, "{}",
                   RenderView::FormatWfiGuestSync(
                       guest, static_cast<RenderView::WfiGuestSyncMode>(Core::Policy::Session().wfi_guest_sync),
                       seconds));
    }

    // docs/critical-path-study.md 10.129 F1: printed at every level while coalesced_signal_wait is not catchup (inactive
    // without the render thread: zeros, said at start as [CoalescedSignalWait]). No alarm: the counters are the finding.
    // Taken every window.
    if (const RenderView::CoalescedSignalCounters::Snapshot signal = RenderView::coalesced_signal_counters.Take();
        Core::Policy::Session().coalesced_signal_wait != Core::Policy::CoalescedSignalWait::Catchup) {
        STATS_LINE(Perf, Basic, false, "{}",
                   RenderView::FormatCoalescedSignal(
                       signal, static_cast<RenderView::CoalescedSignalWaitMode>(Core::Policy::Session().coalesced_signal_wait),
                       seconds));
    }

    // docs/critical-path-study.md 10.133 B2: printed at every level while posted_buffer_ops is not off (inactive without the
    // render thread: zeros, said at start as [PostedBufferOps]); a replay a caller forced inside a buffer operation's scope
    // (must be 0) is the line's alarm. Taken every window.
    if (const RenderView::PostedBufferOpCounters::Snapshot buffer_ops = RenderView::posted_buffer_op_counters.Take();
        Core::Policy::Session().posted_buffer_ops != Core::Policy::PostedBufferOps::Off) {
        STATS_LINE(Perf, Basic, buffer_ops.replayed_early != 0, "{}",
                   RenderView::FormatPostedBufferOps(
                       buffer_ops, static_cast<RenderView::PostedBufferOpsMode>(Core::Policy::Session().posted_buffer_ops),
                       seconds));
    }

    // docs/critical-path-study.md 10.141 DC1: printed at every level while compute_sides=split (Vulkan only: zeros on the
    // other renderers); the orders taken and the census of DC3's refusals. No alarm. Taken every window.
    if (const RenderView::ComputeSidesCounters::Snapshot sides = RenderView::compute_sides_counters.Take();
        Core::Policy::Session().compute_sides == Core::Policy::ComputeSides::Split) {
        STATS_LINE(Perf, Basic, false, "{}", RenderView::FormatComputeSides(sides, seconds));
    }

    // docs/critical-path-study.md 10.153 DC3: printed at every level while posted_dispatch=on (inactive without the render
    // thread or the split order: zeros, said at start as [PostedDispatch]); a forced replay inside the back thread's half
    // (must be 0) is the line's alarm. Taken every window.
    if (const RenderView::PostedDispatchCounters::Snapshot dispatch = RenderView::posted_dispatch_counters.Take();
        Core::Policy::Session().posted_dispatch == Core::Policy::PostedDispatch::On) {
        STATS_LINE(Perf, Basic, dispatch.replayed_early != 0, "{}",
                   RenderView::FormatPostedDispatch(
                       dispatch, RenderPages::counters.dispatch_images.load(std::memory_order_relaxed), seconds,
                       ticks_per_us));
    }

    // docs/critical-path-study.md 10.133 T2: printed at every level while cpu_write_texture_notice is not locked (Vulkan
    // only: zeros on the other renderers); verify's disagreement (must be 0) is the line's alarm. Map counts only with the
    // statistics on, verify always. Taken every window.
    if (const DrawShortcuts::TextureNoticeTotals notice =
            DrawShortcuts::TakeTextureNotice(DrawShortcuts::texture_notice_counters);
        Core::Policy::Session().cpu_write_texture_notice != Core::Policy::CpuWriteTextureNotice::Locked) {
        STATS_LINE(Perf, Basic, notice.disagree != 0, "{}",
                   DrawShortcuts::FormatTextureNotice(
                       notice,
                       Core::Policy::Session().cpu_write_texture_notice == Core::Policy::CpuWriteTextureNotice::Verify,
                       seconds));
    }

    // docs/critical-path-study.md 10.147 FN1: printed at every level while posted_fence is on (inactive without the render
    // thread: zeros, said at start as [PostedFence]). No alarm yet: the counters are the finding. Taken every window.
    if (const RenderView::FencePostCounters::Snapshot fence_post = RenderView::fence_post_counters.Take();
        Core::Policy::Session().posted_fence != Core::Policy::PostedFence::Off) {
        STATS_LINE(Perf, Basic, false, "{}",
                   RenderView::FormatFencePost(fence_post, static_cast<RenderView::PostedFenceMode>(Core::Policy::Session().posted_fence),
                                               seconds));
    }

    // docs/critical-path-study.md 10.144 HT2: printed at every level while handle_table_read=verify (zeros on the other
    // renderers and with gpu_written_lists off, said at start as [HandleTableRead]); a disagreement (must be 0) is also an
    // error in the log (BufferCache::VerifyHandleTableRange). The comparison runs after the download of a lent draw's table
    // range, so its time is part of the draw's but not of the table download span (draw_thread.table_download_ticks).
    // Taken every window.
    {
        auto& verify = shared.gpu_lists.ht_verify;
        const u64 compared = Take(verify[0]);
        const u64 disagree = Take(verify[1]);
        const u64 compared_bytes = Take(verify[2]);
        const u64 partial = Take(verify[3]);
        const u64 unregistered = Take(verify[4]);
        const u64 no_copy = Take(verify[5]);
        const u64 stale = Take(verify[6]);
        const u64 unreadable = Take(verify[7]);
        if (Core::Policy::Session().handle_table_read == Core::Policy::HandleTableRead::Verify) {
            STATS_LINE(Perf, Basic, false,
                       "Handle table read (docs/critical-path-study.md 10.144 HT2, handle_table_read=verify): table "
                       "ranges of lent draws compared with the producers' page copies {:.0f}/s ({:.0f} B/s), disagree "
                       "{:.0f}/s ({} in this game, must be 0); not compared: covered in part {:.0f}/s, not registered "
                       "{:.0f}/s, registered with no copy {:.0f}/s, changed since the copy {:.0f}/s, copy tick not "
                       "done {:.0f}/s",
                       per_s(compared), per_s(compared_bytes), per_s(disagree),
                       shared.gpu_lists.ht_disagree_total.load(std::memory_order_relaxed), per_s(partial),
                       per_s(unregistered), per_s(no_copy), per_s(stale), per_s(unreadable));
        }
    }

    // docs/critical-path-study.md 10.145 UB1: printed at every level while uniform_keep_index is not sweep (zeros where no
    // keep is set: OpenGL, uniform_keep_reuse=off, said at start as [UniformKeepIndex]); verify's disagreement (must be 0)
    // is the line's alarm. Taken every window.
    {
        const u64 asked = Take(shared.keep_index_asked);
        const u64 no_keep = Take(shared.keep_index_none);
        const u64 some = Take(shared.keep_index_some);
        const u64 doubt = Take(shared.keep_index_doubt);
        const u64 ended = Take(shared.keep_index_ended);
        const u64 compared = Take(shared.keep_index_compared);
        const u64 disagree = Take(shared.keep_index_disagree);
        if (const auto keep_mode = Core::Policy::Session().uniform_keep_index;
            keep_mode != Core::Policy::UniformKeepIndex::Sweep) {
            STATS_LINE(Perf, Basic, disagree != 0,
                       "Uniform keep index ({}): writes asked {:.0f}/s: no keep on the pages {:.0f}/s, keeps by page "
                       "{:.0f}/s, swept in doubt {:.0f}/s; keeps ended {:.0f}/s; verify compared {}, disagree {}",
                       keep_mode == Core::Policy::UniformKeepIndex::Verify ? "verify" : "page", per_s(asked), per_s(no_keep),
                       per_s(some), per_s(doubt), per_s(ended), compared, disagree);
        }
    }

    // The ring's entries as the back executed them. Draws, clears, compute, DMA and inline uploads
    // run inside method entries; composites and TickWork inside calls (or inside draws).
    const u64 method_like = d.ring_ticks[0] + d.ring_ticks[1] + d.ring_ticks[2];
    const u64 inside_methods = d.prepare + clear + compute + dma + inline_upload;
    const u64 list_start = Take(shared.list_start);
    const u64 list_end = Take(shared.list_end);
    STATS_LINE(Engine, Full, false,
             "Back thread ring (% of wall time, entries/s): methods {:.1f}% {:.0f}/s, macro writes "
             "{:.1f}% {:.0f}/s, multi-word {:.1f}% {:.0f}/s, calls {:.1f}% {:.0f}/s, other {:.1f}% {:.0f}/s; "
             "methods minus draws/clears/compute/DMA/inline {:.1f}% (method sink {:.1f}%); calls: "
             "list start (held guest writes) {:.1f}%, list end (fences, batched flush) {:.1f}%, rest "
             "{:.1f}%",
             pct(d.ring_ticks[0]), per_s(d.ring_count[0]), pct(d.ring_ticks[1]), per_s(d.ring_count[1]),
             pct(d.ring_ticks[2]), per_s(d.ring_count[2]), pct(d.ring_ticks[3]), per_s(d.ring_count[3]),
             pct(d.ring_ticks[4]), per_s(d.ring_count[4]),
             method_like > inside_methods ? pct(method_like - inside_methods) : 0.0, pct(d.sink_ticks),
             pct(list_start), pct(list_end),
             d.ring_ticks[3] > list_start + list_end ? pct(d.ring_ticks[3] - list_start - list_end)
                                                     : 0.0);
    // V10.3 items 5 and 6 (docs/speed-round.md): the same method entries by the engine they went to.
    STATS_LINE(Engine, Full, false, "{}{}",
             DrawPathStats::FormatRing(std::exchange(ring_by_engine, DrawPathStats::RingByEngine{}), method_costs,
                                       ticks_per_us, wall_ticks, seconds),
             engine_registry.Full() ? " (engine registry full: later engines are not known)" : "");
    method_costs.Reset();
    const u64 readbacks = Take(shared.semaphore_readbacks);
    STATS_LINE(Queries, Medium, false,
             "Fences: coalesced signals run at once {:.0f}/s, at a fence {:.0f}/s; fences {:.0f}/s; "
             "semaphore readbacks from GPU buffers {:.1f}/s, {:.0f} us/s",
             per_s(Take(shared.coalesced_now)), per_s(Take(shared.coalesced_delayed)),
             per_s(Take(shared.fences_signaled)), per_s(readbacks),
             us_per_s(Take(shared.semaphore_readback_ticks)));

    const u64 paths = d.paths[PathBuffer] + d.paths[PathPush] + d.paths[PathSet] + d.paths[PathNone];
    STATS_LINE(Descriptors, Full, false,
             "Back thread descriptors: buffer {:.0f}/s, push {:.0f}/s, set {:.0f}/s, none {:.0f}/s "
             "(of {:.0f}/s); sets kept {:.0f}/s, rewritten for a pipeline bind {:.0f}/s ({:.0f}/s with "
             "the pipeline's last entries); buffer "
             "allocations reused {:.1f}%, {:.0f} new/s with {:.0f} entries each; per draw {:.1f} KB copied, {:.1f} KB compared, {:.1f} KB assigned; ring "
             "exhausted {:.1f}/s, ring frame wait {:.0f} us/s",
             per_s(d.paths[PathBuffer]), per_s(d.paths[PathPush]), per_s(d.paths[PathSet]),
             per_s(d.paths[PathNone]), per_s(paths), per_s(d.set_reused), per_s(d.set_rebound),
             per_s(d.set_rebound_same),
             d.buffer_reused + d.buffer_allocated != 0
                 ? static_cast<double>(d.buffer_reused) * 100.0 /
                       static_cast<double>(d.buffer_reused + d.buffer_allocated)
                 : 0.0,
             per_s(d.buffer_allocated), avg(d.buffer_entries, d.buffer_allocated),
             avg(d.copied_bytes, d.draws) / 1024.0, avg(d.compared_bytes, d.draws) / 1024.0,
             avg(d.assigned_bytes, d.draws) / 1024.0, per_s(d.ring_exhausted),
             us_per_s(d.ring_frame_wait));
    // V10.3 item 1 (docs/speed-round.md): how many draws repeat the last use of their pipeline.
    STATS_LINE(Descriptors, Full, false, "{}", DrawPathStats::FormatCoherence(draw_coherence.Take(), seconds));
    // DP0 (docs/draw-path-plan.md 7.1): the hit rate of keeping 1, 2, 4 or 8 results per pipeline.
    STATS_LINE(Descriptors, Full, false, "{}", DrawPathStats::FormatSimulation(draw_simulation.Take(), seconds));

    const u64 gm_queries = Take(shared.gpu_modified_queries);
    STATS_LINE(Textures, Medium, false,
             "Back thread tables and ranges: handle table downloads {:.1f}/s, {:.0f} us each, {:.0f} "
             "draws since the last compute dispatch, bytes same as the last download {:.0f}%; "
             "compact table builds {:.0f}/s, {:.0f} elements, {:.1f}% changed ({:.0f}/s resized); "
             "null table elements decoded (S13d): outside the buffer {:.0f}/s, excluded by tag {:.0f}/s, "
             "handle past the TIC or TSC table {:.0f}/s; "
             "null views of buffer-backed records (S13.47): integer format {:.0f}/s, no view of the type {:.0f}/s, "
             "aspect is not depth {:.0f}/s, no depth comparison {:.0f}/s; "
             "IsRegionGpuModified {:.0f}/s, true {:.1f}%, within one page {:.1f}%, answered by the page map {:.1f}%",
             per_s(d.table_downloads), avg(d.table_download_ticks, d.table_downloads) / ticks_per_us,
             avg(d.table_draws_since_compute, d.table_downloads),
             d.table_same + d.table_changed != 0
                 ? static_cast<double>(d.table_same) * 100.0 /
                       static_cast<double>(d.table_same + d.table_changed)
                 : 0.0,
             per_s(d.builds), avg(d.build_elements, d.builds),
             d.build_elements != 0 ? static_cast<double>(d.build_changed) * 100.0 /
                                         static_cast<double>(d.build_elements)
                                   : 0.0,
             per_s(d.build_resized), per_s(Take(shared.table_element_outside)),
             per_s(Take(shared.table_element_excluded)), per_s(Take(shared.table_element_handle_limits)),
             per_s(Take(shared.buffer_view_null_integer)), per_s(Take(shared.buffer_view_null_no_handle)),
             per_s(Take(shared.buffer_view_null_not_depth)), per_s(Take(shared.buffer_view_null_no_depth_compare)),
             per_s(gm_queries),
             gm_queries != 0 ? static_cast<double>(Take(shared.gpu_modified_true)) * 100.0 /
                                   static_cast<double>(gm_queries)
                             : 0.0,
             gm_queries != 0 ? static_cast<double>(Take(shared.gpu_modified_one_page)) * 100.0 /
                                   static_cast<double>(gm_queries)
                             : 0.0,
             gm_queries != 0 ? static_cast<double>(Take(shared.gpu_modified_by_map)) * 100.0 /
                                   static_cast<double>(gm_queries)
                             : 0.0);

    STATS_LINE(Textures, Medium, false,
             "Single records (S13c): resolved {:.0f}/s, excluded by tag {:.0f}/s, null view for an undefined index {:.0f}/s, "
             "an index past the table {:.0f}/s, an unmapped record {:.0f}/s, a handle past the TIC or TSC table {:.0f}/s; "
             "index words read from an unbound constant buffer {:.0f}/s; one-element tables reused {:.0f}/s, rebuilt {:.0f}/s",
             per_s(Take(shared.single_record_resolved)), per_s(Take(shared.single_record_excluded)),
             per_s(Take(shared.single_record_index_undefined)), per_s(Take(shared.single_record_index_outside)),
             per_s(Take(shared.single_record_unmapped)), per_s(Take(shared.single_record_handle_limits)),
             per_s(Take(shared.single_record_cbuf_unbound)), per_s(Take(shared.single_record_table_reused)),
             per_s(Take(shared.single_record_table_built)));

    {
        // perf-ledger.md 4, P8: what the view resolution of graphics draws (the `resolve` span) does. The times are of the
        // paths that do work, exclusive of each other; the path of a cache hit has no stamp and is the rest of the span.
        // Uploads are counted wherever the texture cache makes them, inside a resolution or not.
        const u64 first_n = Take(shared.image_upload_first_n), first_bytes = Take(shared.image_upload_first_bytes);
        const u64 resent_n = Take(shared.image_upload_resent_n), resent_bytes = Take(shared.image_upload_resent_bytes);
        const u64 same_n = Take(shared.image_upload_same_n), same_bytes = Take(shared.image_upload_same_bytes);
        const u64 unhashed = Take(shared.image_upload_unhashed_n);
        const u64 unhashed_bytes = Take(shared.image_upload_unhashed_bytes);
        const u64 distinct = Take(shared.image_upload_distinct);
        // The interval ends here: the texture cache counts the resends of an image from zero in the next one. The most
        // resent image is read field by field without the cache lock, so it may mix two images (statistics only).
        const u64 interval = shared.image_upload_interval.fetch_add(1, std::memory_order_relaxed);
        const bool top_valid = shared.image_upload_top_interval.load(std::memory_order_relaxed) == interval && resent_n != 0;
        const u64 top_n = top_valid ? shared.image_upload_top_n.load(std::memory_order_relaxed) : 0;
        const u64 top_address = top_valid ? shared.image_upload_top_address.load(std::memory_order_relaxed) : 0;
        const u64 top_bytes = top_valid ? shared.image_upload_top_bytes.load(std::memory_order_relaxed) : 0;
        const u64 top_format = top_valid ? shared.image_upload_top_format.load(std::memory_order_relaxed) : 0;
        const u64 top_extent = top_valid ? shared.image_upload_top_extent.load(std::memory_order_relaxed) : 0;
        const u64 marks = Take(shared.image_marks), small_marks = Take(shared.image_small_marks);
        const u64 small_mark_bytes = Take(shared.image_small_mark_bytes);
        const auto share = [](u64 part, u64 whole) {
            return whole != 0 ? static_cast<double>(part) * 100.0 / static_cast<double>(whole) : 0.0;
        };
        const auto kib_per_s = [seconds](u64 bytes) { return static_cast<double>(bytes) / 1024.0 / seconds; };
        const auto ms = [ticks_per_us](u64 ticks) { return static_cast<double>(ticks) / ticks_per_us / 1000.0; };
        // V2.1 (docs/speed-round.md): the image delete path by part, per deleted image.
        const u64 delete_timed = Take(shared.image_delete_timed);
        const std::array<u64, 3> delete_ticks{Take(shared.image_delete_ticks[0]), Take(shared.image_delete_ticks[1]),
                                              Take(shared.image_delete_ticks[2])};
        const auto per_delete = [ticks_per_us, delete_timed](u64 ticks) {
            return delete_timed != 0 ? static_cast<double>(ticks) / ticks_per_us / static_cast<double>(delete_timed)
                                     : 0.0;
        };
        // The counters of the Video memory line below are taken here, once: the line shares them with item (7) and with
        // "Images created {}/s, deleted {}/s" of this line, so neither line leaves residue for the other.
        const u64 images_created_n = Take(shared.images_created);
        const u64 images_deleted_n = Take(shared.images_deleted);
        const std::array<u64, 9> deleted_by{Take(shared.images_deleted_by[0]), Take(shared.images_deleted_by[1]),
                                            Take(shared.images_deleted_by[2]), Take(shared.images_deleted_by[3]),
                                            Take(shared.images_deleted_by[4]), Take(shared.images_deleted_by[5]),
                                            Take(shared.images_deleted_by[6]), Take(shared.images_deleted_by[7]),
                                            Take(shared.images_deleted_by[8])};
        // The superseded target sweep (docs/gpu-contract-inventory.md 7.10.37): its deletions are deleted_by[8]; the
        // bytes are shared with the Video memory line too.
        const u64 superseded_bytes = Take(shared.superseded_deleted_bytes);
        const auto mib_per_s = [seconds](u64 bytes) {
            return static_cast<double>(bytes) / 1024.0 / 1024.0 / seconds;
        };
        STATS_LINE(Textures, Full, false,
                 "View resolution (P8): {:.0f} calls/s for {:.0f} views/s. "
                 "(1) images resent {:.0f}/s, {:.0f} KiB/s, of which with the bytes of the last upload {:.1f}% of the bytes "
                 "({:.0f}/s, {:.0f} KiB/s); first uploads {:.0f}/s, {:.0f} KiB/s; not hashed {:.0f}/s, of which accelerated "
                 "uploads {:.0f} KiB/s (the rest: async decode or unswizzle, MSAA). "
                 "(2) work inside the resolution, exclusive, us/s (times/s): new table entry {:.0f} ({:.0f}), image "
                 "creation and overlaps {:.0f} ({:.0f}), upload {:.0f} ({:.0f}), aliases {:.0f} ({:.0f}); a cache hit is "
                 "not timed (the rest of the resolve span). "
                 "(3) call with the most work: {:.2f} ms of work (not its duration), {} images created, {} uploads of "
                 "{} KiB, {} new table entries. "
                 "(4) distinct images resent {}, the most resent {:#x} {}x{} format {} of {} B, {} times. "
                 "(5) writes that marked an image as modified {:.0f}/s, of which covering under 1% of the image "
                 "{:.0f}/s ({:.1f}%, {:.0f} KiB/s of images marked so). "
                 "(6) image table entries read for the first time {:.0f}/s, rewritten {:.0f}/s. "
                 "Images created {:.0f}/s, deleted {:.0f}/s. "
                 "(7) deleted by: the collector {:.0f}/s, the collector above the expected memory {:.0f}/s, above the "
                 "critical memory {:.0f}/s, an unmapped range {:.0f}/s, an overlap copied into a new image {:.0f}/s, an "
                 "overlap not merged {:.0f}/s, other {:.0f}/s; texture memory at the last frame {} MiB used, {} MiB "
                 "expected, {} MiB critical; the driver's budget for the same heaps at the last frame {} MiB (0: not "
                 "reported). "
                 "(8) created at an address where an image was deleted in this interval or the last: the same shape "
                 "{:.0f}/s, another size {:.0f}/s, another format {:.0f}/s; nowhere such {:.0f}/s. "
                 "(9) render targets created: by a clear that covers them, without upload {:.0f}/s, {:.0f} KiB/s not "
                 "uploaded; by a clear that does not cover them, for a channel or aspect {:.0f}/s, layers or levels "
                 "{:.0f}/s, area, samples or a clear that may not run {:.0f}/s, a copy or alias to receive {:.0f}/s; outside a "
                 "clear {:.0f}/s; "
                 "images whose guest range is inside a target created by a clear that covers it {:.0f}/s, {:.0f} KiB/s "
                 "(counted, not deleted). "
                 "(10) of the area reason of (9), depth targets the clear would cover but for being larger than the "
                 "framebuffer area {:.0f}/s; the collector waited for the GPU {:.0f} times/s for {:.0f} us/s and "
                 "downloaded {:.0f} images/s. "
                 "(11) images discarded without download for being inside a target created by a clear that covers it "
                 "{:.0f}/s, {:.0f} KiB/s; discards refused because the record of ranges is full {:.0f}/s; images kept "
                 "because bound as another target {:.0f}/s; reads through the texture cache that touch a discarded "
                 "range and lose nothing {:.0f}/s; alarms since the process started: {} such reads that may lose bytes, and commands read "
                 "inside a discarded range: {} command lists, {} lists captured at submission, {} indirect draw "
                 "arguments, {} indirect draw counts, {} indirect dispatch arguments. "
                 "(12) allocator memory at the first frame of the interval: device-local heaps {} MiB reserved in "
                 "blocks, {} MiB allocated inside them; all heaps {} MiB reserved, {} MiB allocated. "
                 "(13) image deletions timed {:.0f}/s, us per deleted image: the channel tables (validation stamp and "
                 "invalidation) {:.2f}, the view references {:.2f}, the rest of the deletion {:.2f} (five clock reads per "
                 "deletion, included). "
                 "(14) superseded render targets (7.10.37): deleted without download by the sweep {:.0f}/s, {:.1f} "
                 "MiB/s; looked at and kept: not GPU-only {:.0f}/s, shape {:.0f}/s, read by the CPU {:.0f}/s, used in "
                 "the last 60 frames {:.0f}/s, bound {:.0f}/s, download queued {:.0f}/s, not covered by a newer image "
                 "{:.0f}/s, refused because the record of ranges is full {:.0f}/s; superseded images alive at the last "
                 "full pass {} ({} MiB)",
                 per_s(d.resolve_calls), per_s(d.resolve_views),
                 per_s(resent_n), kib_per_s(resent_bytes), share(same_bytes, resent_bytes), per_s(same_n),
                 kib_per_s(same_bytes), per_s(first_n), kib_per_s(first_bytes), per_s(unhashed), kib_per_s(unhashed_bytes),
                 us_per_s(d.resolve_ticks[0]), per_s(d.resolve_count[0]), us_per_s(d.resolve_ticks[1]),
                 per_s(d.resolve_count[1]), us_per_s(d.resolve_ticks[2]), per_s(d.resolve_count[2]),
                 us_per_s(d.resolve_ticks[3]), per_s(d.resolve_count[3]),
                 ms(d.resolve_worst_ticks), d.resolve_worst_created, d.resolve_worst_uploads,
                 d.resolve_worst_upload_bytes / 1024, d.resolve_worst_new_entries,
                 distinct, top_address, top_extent & 0xffffffffULL, top_extent >> 32, top_format, top_bytes, top_n,
                 per_s(marks), per_s(small_marks), share(small_marks, marks), kib_per_s(small_mark_bytes),
                 per_s(Take(shared.image_entry_first)), per_s(Take(shared.image_entry_rewritten)),
                 per_s(images_created_n), per_s(images_deleted_n),
                 per_s(deleted_by[1]), per_s(deleted_by[2]), per_s(deleted_by[3]), per_s(deleted_by[4]),
                 per_s(deleted_by[5]), per_s(deleted_by[6]), per_s(deleted_by[0]),
                 shared.image_memory_used.load(std::memory_order_relaxed) >> 20,
                 shared.image_memory_expected.load(std::memory_order_relaxed) >> 20,
                 shared.image_memory_critical.load(std::memory_order_relaxed) >> 20,
                 shared.image_memory_budget.load(std::memory_order_relaxed) >> 20,
                 per_s(Take(shared.images_created_from[1])), per_s(Take(shared.images_created_from[2])),
                 per_s(Take(shared.images_created_from[3])), per_s(Take(shared.images_created_from[0])),
                 per_s(Take(shared.render_targets_created_in_clear[0])),
                 kib_per_s(Take(shared.render_target_covered_bytes)),
                 per_s(Take(shared.render_targets_created_in_clear[1])),
                 per_s(Take(shared.render_targets_created_in_clear[2])),
                 per_s(Take(shared.render_targets_created_in_clear[3])),
                 per_s(Take(shared.render_targets_created_in_clear[4])),
                 per_s(Take(shared.render_targets_created_outside_clear)),
                 per_s(Take(shared.images_inside_covered_target)),
                 kib_per_s(Take(shared.images_inside_covered_target_bytes)),
                 per_s(Take(shared.render_targets_depth_larger_than_area)),
                 per_s(Take(shared.collector_gpu_waits)), us_per_s(Take(shared.collector_gpu_wait_ticks)),
                 per_s(Take(shared.collector_downloads)),
                 per_s(deleted_by[7]), kib_per_s(Take(shared.contained_discarded_bytes)),
                 per_s(Take(shared.contained_refused_full)), per_s(Take(shared.contained_kept_bound)),
                 per_s(Take(shared.contained_harmless_reads)),
                 DiscardWatch::counters.cover_alarms.load(std::memory_order_relaxed),
                 DiscardWatch::counters.reader_alarms[0].load(std::memory_order_relaxed),
                 DiscardWatch::counters.reader_alarms[1].load(std::memory_order_relaxed),
                 DiscardWatch::counters.reader_alarms[2].load(std::memory_order_relaxed),
                 DiscardWatch::counters.reader_alarms[3].load(std::memory_order_relaxed),
                 DiscardWatch::counters.reader_alarms[4].load(std::memory_order_relaxed),
                 shared.allocator_device_local_reserved.load(std::memory_order_relaxed) >> 20,
                 shared.allocator_device_local_allocated.load(std::memory_order_relaxed) >> 20,
                 shared.allocator_reserved.load(std::memory_order_relaxed) >> 20,
                 shared.allocator_allocated.load(std::memory_order_relaxed) >> 20,
                 per_s(delete_timed), per_delete(delete_ticks[0]), per_delete(delete_ticks[1]),
                 per_delete(delete_ticks[2]),
                 per_s(deleted_by[8]), mib_per_s(superseded_bytes), per_s(Take(shared.superseded_kept[1])),
                 per_s(Take(shared.superseded_kept[2])), per_s(Take(shared.superseded_kept[3])),
                 per_s(Take(shared.superseded_kept[4])), per_s(Take(shared.superseded_kept[5])),
                 per_s(Take(shared.superseded_kept[6])), per_s(Take(shared.superseded_kept[7])),
                 per_s(Take(shared.superseded_kept[0])), shared.superseded_alive.load(std::memory_order_relaxed),
                 shared.superseded_alive_bytes.load(std::memory_order_relaxed) >> 20);

        // The video memory picture, at the basic level so that every measured run records it: the device's own usage and
        // budget (one read per report, through the accessor of the performance overlay) beside the texture cache's own
        // accounting and the images created and deleted in the window, to tell a run that is filling the memory from one
        // that is not. The cache's figures are those stored at its last TickFrame (the same as item (7) above); the
        // images are the counters taken above, not a second count. Statistics only.
        u64 device_used{}, device_budget{};
        const bool device_known = emit && video_memory_query != nullptr &&
                                  BackStatsSelection::Prints(selection, BackStatsSelection::Group::Textures,
                                                             BackStatsSelection::Level::Basic, false) &&
                                  video_memory_query(video_memory_context, device_used, device_budget);
        STATS_LINE(Textures, Basic, false,
                   "Video memory: device {}; texture cache {} MiB (collector expected {}, critical {} MiB); images "
                   "created {:.0f}/s, deleted {:.0f}/s (by the collector {:.0f}/s, by the superseded target sweep "
                   "{:.0f}/s, {:.1f} MiB/s)",
                   device_known ? fmt::format("used {} of {} MiB", device_used >> 20, device_budget >> 20)
                                : std::string{"not available"},
                   shared.image_memory_used.load(std::memory_order_relaxed) >> 20,
                   shared.image_memory_expected.load(std::memory_order_relaxed) >> 20,
                   shared.image_memory_critical.load(std::memory_order_relaxed) >> 20, per_s(images_created_n),
                   per_s(images_deleted_n), per_s(deleted_by[1] + deleted_by[2] + deleted_by[3]), per_s(deleted_by[8]),
                   mib_per_s(superseded_bytes));

        // VM-1 (7.10.43, VM-1-D2 7.10.46): how far the collector's passes reach: the passes, those cut by each cap while
        // deletions were left (the next image of the right age was denied), the images looked at and walked, the images
        // skipped by reason, and the clock of each real pass with what that pass walked and downloaded. One window of
        // passes taken whole, every window.
        const VideoCommon::CollectorBudget::ReachTotals reach = shared.collector_reach.Take();
        const auto reach_pct = [&reach](u64 part) {
            return reach.passes != 0 ? 100.0 * static_cast<double>(part) / static_cast<double>(reach.passes) : 0.0;
        };
        const auto reach_per_pass = [&reach](u64 sum) {
            return reach.passes != 0 ? static_cast<double>(sum) / static_cast<double>(reach.passes) : 0.0;
        };
        STATS_LINE(Textures, Medium, false,
                   "Collector reach (VM-1): passes {:.0f}/s, cut with deletions left by the cap of {} images looked at "
                   "{:.0f}/s ({:.0f}% of the passes), by the cap of {} images walked (skip-free only) {:.0f}/s "
                   "({:.0f}%); images looked at {:.1f} per pass, walked {:.1f} per pass; skipped: costly to load "
                   "{:.0f}/s, must be downloaded {:.0f}/s, decoding {:.0f}/s; pass clock: mean {:.0f} us, max {:.0f} us "
                   "(walked {}, downloads {}), above {} us {:.0f}/s ({:.0f}%{}), downloads {:.2f} per pass",
                   per_s(reach.passes), VideoCommon::CollectorBudget::MaxExamined, per_s(reach.cut_examined),
                   reach_pct(reach.cut_examined), VideoCommon::CollectorBudget::MaxWalked, per_s(reach.cut_walked),
                   reach_pct(reach.cut_walked), reach_per_pass(reach.examined), reach_per_pass(reach.walked),
                   per_s(reach.skipped[0]), per_s(reach.skipped[1]), per_s(reach.skipped[2]),
                   reach_per_pass(reach.ticks_sum) / ticks_per_us,
                   static_cast<double>(reach.ticks_max) / ticks_per_us, reach.max_walked, reach.max_downloads,
                   VideoCommon::CollectorBudget::SlowPassMicros, per_s(reach.slow), reach_pct(reach.slow),
                   reach.unrated != 0 ? fmt::format("; {} passes not judged, the clock rate was not known yet", reach.unrated)
                                      : std::string{},
                   reach_per_pass(reach.downloads));

        // VM-0 (docs/gpu-contract-inventory.md 7.10.38, 7.10.40): what the live images are, by class and by age since their
        // last use (images/MiB; frames: up to 50, 51 to 600, above 600), from a sample taken on request: this report asks
        // for the next one, the cache's thread takes it in its next frame, and the line says which sample it reads (new:
        // the one asked for in the previous report; reused: an older one; absent; in progress), when it was taken, and
        // the totals of that same sample: the census (accounted bytes of the registered images), the scaled copies apart,
        // and the total the collector used in that frame, from the driver's heaps or the estimate, with the change of
        // each since the previous new sample. The flows (created and deleted MiB per class) are of this report's window,
        // not of the sample. The pass is the cost in the line; the strings are built only when the line is written.
        const bool census_line = emit && BackStatsSelection::Prints(selection, BackStatsSelection::Group::Textures,
                                                                    BackStatsSelection::Level::Medium, false);
        std::array<u64, VideoMemoryCensus::ClassCount> flow_created{}, flow_deleted{};
        for (size_t cls = 0; cls < VideoMemoryCensus::ClassCount; ++cls) {
            flow_created[cls] = Take(shared.video_memory_created_bytes[cls]);
            flow_deleted[cls] = Take(shared.video_memory_deleted_bytes[cls]);
        }
        if (census_line) {
            // One coherent copy of the sample or none (VideoMemoryCensus::SampleBox): every field printed, the history and
            // the comparison below are of the generation named in the line, reused or new.
            VideoMemoryCensus::Sample sample;
            const bool coherent = shared.video_memory_sample.Read(sample);
            const auto state = VideoMemoryCensus::Judge(coherent, sample.request, census_expected);
            const char* const state_name = state == VideoMemoryCensus::SampleState::New          ? "new"
                                           : state == VideoMemoryCensus::SampleState::Reused     ? "reused"
                                           : state == VideoMemoryCensus::SampleState::InProgress ? "in progress"
                                                                                                 : "absent";
            std::string body = "no cells";
            if (state == VideoMemoryCensus::SampleState::New || state == VideoMemoryCensus::SampleState::Reused) {
                constexpr std::array<const char*, VideoMemoryCensus::ClassCount> class_names{
                    "costly-load", "needs-download", "bad-overlap", "other"};
                u64 census_total = 0;
                std::string classes;
                for (size_t cls = 0; cls < VideoMemoryCensus::ClassCount; ++cls) {
                    std::string ages;
                    u64 images_total = 0, bytes_total = 0;
                    for (size_t age = 0; age < VideoMemoryCensus::AgeCount; ++age) {
                        const size_t cell = cls * VideoMemoryCensus::AgeCount + age;
                        const u64 n = sample.images[cell];
                        const u64 b = sample.bytes[cell];
                        images_total += n;
                        bytes_total += b;
                        ages += fmt::format("{}{}/{}", age == 0 ? "" : " ", n, b >> 20);
                    }
                    census_total += bytes_total;
                    classes += fmt::format("{}{} {}/{} MiB (age {}; flow in this window: created {} MiB, deleted {} MiB)",
                                           cls == 0 ? "" : "; ", class_names[cls], images_total, bytes_total >> 20, ages,
                                           flow_created[cls] >> 20, flow_deleted[cls] >> 20);
                }
                std::string change = "no earlier sample to compare";
                if (census_prev_seq != 0 && census_prev_seq != sample.request) {
                    const s64 census_change = VideoMemoryCensus::Change(census_prev_total, census_total);
                    const s64 collector_change = VideoMemoryCensus::Change(census_prev_collector, sample.collector_total);
                    const auto explained = VideoMemoryCensus::ExplainedPercent(census_change, collector_change);
                    change = fmt::format("since sample {}: census {:+d} MiB, collector total {:+d} MiB, {}", census_prev_seq,
                                         census_change >> 20, collector_change >> 20,
                                         explained ? fmt::format("census explains {}% of the growth", *explained)
                                                   : std::string{"the collector total did not grow: nothing to explain"});
                }
                // The history advances only with a coherent sample (this branch), once per generation.
                census_prev_seq = sample.request;
                census_prev_total = census_total;
                census_prev_collector = sample.collector_total;
                const double age_s = static_cast<double>(VideoMemoryCensus::AgeTicks(now_stamp, sample.stamp)) /
                                     (ticks_per_us * 1e6);
                body = fmt::format("{}; census total {} MiB, scaled copies apart {} MiB, collector total {} MiB (taken in "
                                   "the sample's frame after the superseded target sweep and before the collector's pass; {}); "
                                   "{}; last pass {:.0f} us; taken {:.1f} s before this report; census passes {}",
                                   classes, census_total >> 20, sample.scaled_bytes >> 20, sample.collector_total >> 20,
                                   sample.collector_from_driver ? "from the driver's heaps, less the sentenced images"
                                                                : "estimate",
                                   change, static_cast<double>(sample.pass_ticks) / ticks_per_us, age_s, sample.passes);
            }
            ::Common::Log::FmtLogMessage(::Common::Log::Class::Render_Vulkan, ::Common::Log::Level::Info, __FILE__, __LINE__,
                                         __func__,
                                         "Video memory by class (VM-0, accounted bytes as the collector sums them, images/MiB "
                                         "by age <=50, 51-600, >600 frames since the last use): sample {} ({}; the previous "
                                         "report asked for sample {}): {}",
                                         sample.request, state_name, census_expected, body);
        }
        // The request for the next report's sample, from the report that reads this one: a drain asks too, so that the
        // first window has one. 3.38: only while the line prints (a selection without it asks for no pass at all).
        if (BackStatsSelection::Prints(selection, BackStatsSelection::Group::Textures, BackStatsSelection::Level::Medium,
                                       false)) {
            census_expected = shared.video_memory_requested.fetch_add(1, std::memory_order_acq_rel) + 1;
        }

        // perf-ledger.md 4, P8, metric 13: the upload path by step. Only uploads that read and convert guest bytes on the
        // CPU are timed (the async decode and unswizzle and MSAA are not); the acquisition of the staging buffer and the
        // barrier around it are in no step. The hash is the diagnostic's own cost, inside the path it measures.
        static_assert(VideoCommon::ResolveStats::StageCount == std::tuple_size_v<decltype(shared.upload_stage_ticks)>);
        const u64 timed = Take(shared.upload_timed_n);
        std::array<u64, VideoCommon::ResolveStats::StageCount> stage_ticks{};
        for (size_t stage = 0; stage < stage_ticks.size(); ++stage) {
            stage_ticks[stage] = Take(shared.upload_stage_ticks[stage]);
        }
        const bool costs_valid = shared.upload_cost_interval.load(std::memory_order_relaxed) == interval;
        struct DearUpload {
            u64 ticks, bytes, format, extent;
        };
        std::array<DearUpload, 3> dear{};
        for (size_t slot = 0; slot < dear.size(); ++slot) {
            if (costs_valid) {
                dear[slot] = {shared.upload_cost_ticks[slot].load(std::memory_order_relaxed),
                              shared.upload_cost_bytes[slot].load(std::memory_order_relaxed),
                              shared.upload_cost_format[slot].load(std::memory_order_relaxed),
                              shared.upload_cost_extent[slot].load(std::memory_order_relaxed)};
            }
        }
        // The alarm of the line: a temporary allocation failure since the last report (the counter is a process total).
        const u64 astc_failures = shared.astc_transcode_allocation_failures.load(std::memory_order_relaxed);
        static u64 astc_failures_reported{};
        const bool astc_failures_rose = astc_failures > astc_failures_reported;
        astc_failures_reported = astc_failures;
        const char* const top_path_name = VideoCommon::ResolveStats::CreatePathName(
            top_valid ? shared.image_upload_top_path.load(std::memory_order_relaxed) : 0);
        if (!full_form(BackStatsSelection::Group::Upload, BackStatsSelection::Level::Full)) {
            STATS_ALARM_ONLY(astc_failures_rose,
                             "Upload path (P8, metric 13): ASTC transcode temporary allocation failures so far {} (alarm; "
                             "{})",
                             astc_failures, NOT_MEASURED);
        }
        STATS_LINE(Upload, Full, false,
                 "Upload path (P8, metric 13): {:.0f} uploads/s timed; us/s by step: guest memory read {:.0f}, "
                 "unswizzle {:.0f}, format conversion {:.0f}, recording the command {:.0f} (the accelerated upload "
                 "unswizzles on the GPU: its dispatch is in the command), the diagnostic's own hash {:.0f}. "
                 "The three dearest uploads of the interval (without the hash), format / extent / guest bytes / ms: "
                 "{} / {}x{} / {} B / {:.3f}; {} / {}x{} / {} B / {:.3f}; {} / {}x{} / {} B / {:.3f}. "
                 "The image resent most, {:#x}, was created as: {}. "
                 "ASTC (7.11.12): transcoded to BC on the GPU {:.0f}/s ({:.2f} MiB/s of guest bytes), converted on the "
                 "CPU {:.0f}/s; transcode temporaries, peak of the interval: in flight {} KiB, free {} KiB; created off "
                 "the transcode route {:.0f}/s not 2D or deeper than 1, {:.0f}/s for a capability; temporary allocation "
                 "failures so far {}",
                 per_s(timed), us_per_s(stage_ticks[0]), us_per_s(stage_ticks[1]), us_per_s(stage_ticks[2]),
                 us_per_s(stage_ticks[3]), us_per_s(stage_ticks[4]),
                 dear[0].format, dear[0].extent & 0xffffffffULL, dear[0].extent >> 32, dear[0].bytes, ms(dear[0].ticks),
                 dear[1].format, dear[1].extent & 0xffffffffULL, dear[1].extent >> 32, dear[1].bytes, ms(dear[1].ticks),
                 dear[2].format, dear[2].extent & 0xffffffffULL, dear[2].extent >> 32, dear[2].bytes, ms(dear[2].ticks),
                 top_address, top_path_name,
                 per_s(Take(shared.astc_gpu_transcodes)),
                 per_s(Take(shared.astc_gpu_transcode_bytes)) / (1024.0 * 1024.0),
                 per_s(Take(shared.astc_cpu_conversions)),
                 Take(shared.astc_temporary_in_flight_peak) >> 10, Take(shared.astc_temporary_free_peak) >> 10,
                 per_s(Take(shared.astc_route_refused[0])), per_s(Take(shared.astc_route_refused[1])),
                 astc_failures);

        // D1 (docs/ocarina-walk-design.md 9.2): why a new image of 1 MiB or more was uploaded. Interference: a loop over
        // the join's copies already computed, for those images only; no guest memory is read.
        std::array<u64, 12> uncovered{};
        for (size_t i = 0; i < uncovered.size(); ++i) {
            uncovered[i] = Take(shared.join_clear_uncovered[i]);
        }
        const bool join_top_valid = shared.join_top_interval.load(std::memory_order_relaxed) == interval;
        const auto join_top = [&](const std::atomic<u64>& field) {
            return join_top_valid ? field.load(std::memory_order_relaxed) : 0;
        };
        STATS_LINE(Upload, Full, false,
                 "New images from a join, 1 MiB or more (D1): uploaded / not uploaded, per s and KiB/s, by path: render "
                 "target in a clear {:.0f} ({:.0f}) / {:.0f} ({:.0f}), sampled texture {:.0f} ({:.0f}) / {:.0f} ({:.0f}), "
                 "other {:.0f} ({:.0f}) / {:.0f} ({:.0f}). Upload skipped, a whole alias copy covers it (P-2a), per s "
                 "(KiB/s): render target in a clear {:.0f} ({:.0f}), sampled texture {:.0f} ({:.0f}), other {:.0f} "
                 "({:.0f}). Render targets in a clear not covered, per s, colour/depth/"
                 "depth-stencil: channel or aspect {:.0f}/{:.0f}/{:.0f}, layers or levels {:.0f}/{:.0f}/{:.0f}, area "
                 "{:.0f}/{:.0f}/{:.0f}, receives contents {:.0f}/{:.0f}/{:.0f}. Uploaded with a join copy {:.0f}/s "
                 "({:.0f} KiB/s), with an alias copy that writes the whole image (deferred upload) {:.0f}/s "
                 "({:.0f} KiB/s). "
                 "Address created most {:#x}: {}",
                 per_s(Take(shared.join_uploaded_n[0])), kib_per_s(Take(shared.join_uploaded_bytes[0])),
                 per_s(Take(shared.join_skipped_n[0])), kib_per_s(Take(shared.join_skipped_bytes[0])),
                 per_s(Take(shared.join_uploaded_n[1])), kib_per_s(Take(shared.join_uploaded_bytes[1])),
                 per_s(Take(shared.join_skipped_n[1])), kib_per_s(Take(shared.join_skipped_bytes[1])),
                 per_s(Take(shared.join_uploaded_n[2])), kib_per_s(Take(shared.join_uploaded_bytes[2])),
                 per_s(Take(shared.join_skipped_n[2])), kib_per_s(Take(shared.join_skipped_bytes[2])),
                 per_s(Take(shared.join_alias_skipped_n[0])), kib_per_s(Take(shared.join_alias_skipped_bytes[0])),
                 per_s(Take(shared.join_alias_skipped_n[1])), kib_per_s(Take(shared.join_alias_skipped_bytes[1])),
                 per_s(Take(shared.join_alias_skipped_n[2])), kib_per_s(Take(shared.join_alias_skipped_bytes[2])),
                 per_s(uncovered[0]), per_s(uncovered[1]), per_s(uncovered[2]), per_s(uncovered[3]),
                 per_s(uncovered[4]), per_s(uncovered[5]), per_s(uncovered[6]), per_s(uncovered[7]),
                 per_s(uncovered[8]), per_s(uncovered[9]), per_s(uncovered[10]), per_s(uncovered[11]),
                 per_s(Take(shared.join_with_copy_n)), kib_per_s(Take(shared.join_with_copy_bytes)),
                 per_s(Take(shared.join_whole_copy_n)), kib_per_s(Take(shared.join_whole_copy_bytes)),
                 join_top(shared.join_top_address),
                 AliasCover::DescribeSizes(AliasCover::RecreatedSizes::Top{
                     .address = join_top(shared.join_top_address),
                     .created = join_top(shared.join_top_created),
                     .distinct = join_top(shared.join_top_distinct),
                     .min_side = static_cast<u32>(join_top(shared.join_top_min_side)),
                     .max_side = static_cast<u32>(join_top(shared.join_top_max_side)),
                     .non_square = join_top(shared.join_top_non_square),
                     .saturated = join_top(shared.join_top_saturated) != 0,
                 }));

        // D3 (docs/ocarina-walk-design.md 9.3): 3D register writes as applied, and those that repeat the value. The
        // table is the draw thread's, and this report runs on it. Interference: a compare and a counter per applied
        // write with the statistics on.
        const auto most_text = [&] {
            std::string text;
            for (const auto& entry : register_write_repeats.MostRepeated()) {
                if (entry.repeats == 0) {
                    break;
                }
                text += fmt::format("{}{:#x}: {:.0f}", text.empty() ? "" : ", ", entry.method, per_s(entry.repeats));
            }
            return text.empty() ? std::string{"none"} : text;
        };
        const auto outside_text = [&] {
            const u64 outside = register_write_repeats.Outside();
            return outside != 0 ? fmt::format(" (and {} outside the table)", outside) : std::string{};
        };
        STATS_LINE(Engine, Full, false,
                 "Register writes applied to the 3D engine (D3): direct {:.0f}/s, of which repeating the register's "
                 "value {:.0f}/s; from macros {:.0f}/s, of which repeating {:.0f}/s. Methods repeated most, per s: "
                 "{}{}. A repeat is not proof that the write has no effect",
                 per_s(Take(shared.register_writes_applied[0])), per_s(Take(shared.register_writes_repeated[0])),
                 per_s(Take(shared.register_writes_applied[1])), per_s(Take(shared.register_writes_repeated[1])),
                 most_text(), outside_text());
        register_write_repeats.Reset();
        // V10.3 item 5 (docs/speed-round.md): the same macros' writes as the split's front sent them, and the runs of
        // not-executable writes a block would carry. Zeros without the split's front macros.
        STATS_LINE(Engine, Full, false, "{}",
                 DrawPathStats::FormatMacroWrites(DrawPathStats::TakeMacro(shared.macro_writes), seconds));
        // docs/draw-path-plan.md 14.1 (MD-0): how many macro memory reads could skip the drain under each rule. Zeros
        // without the front's macros. Every read still drains.
        STATS_LINE(Engine, Full, false, "{}",
                   MacroReadSim::FormatMacroReads(MacroReadSim::TakeCounters(shared.macro_reads), seconds));
        // docs/draw-path-plan.md 14.3 (MD): the mechanism that answers macro memory reads without the drain. Printed only
        // while one runs (policy macro_memory_reads=verify|snapshot, snapshot by default); at drain nothing is printed. The window is taken
        // either way, so a line out of the level leaves no residue.
        if (const auto md = MacroReadMd::TakeCounters(shared.macro_md); md.mode != MacroReadMd::Mode::Drain) {
            STATS_LINE(Engine, Full, false, "{}", MacroReadMd::FormatMacroMd(md, seconds));
            // The miss reason "unranged writer or host wait since" by its source, and its ceiling (statistics only).
            STATS_LINE(Engine, Full, false, "{}", MacroReadMd::FormatMacroMdCauses(md, seconds));
            // Which misses relaxed rules would answer, and whether rightly (statistics only, the MD what-if).
            STATS_LINE(Engine, Full, false, "{}", MacroReadMd::FormatMacroMdWhatIf(md, seconds));
            // The reads by the class of the macro that made them: could it run whole on the back (FrontRunOnBack what-if)?
            STATS_LINE(Engine, Full, false, "{}", MacroReadMd::FormatMacroMdByMacro(md, ticks_per_us, seconds));
        }
        // Policy macro_on_back (video_core/macro_on_back.h): the calls run whole on the back and the front's waits for
        // them. Printed while a front state runs the policy; the window is taken either way. The alarm: an escape, a
        // demotion or a verify difference since the last report (process totals, never taken).
        if (const auto on_back = MacroOnBack::TakeCounters(shared.macro_on_back); on_back.mode != MacroOnBack::Mode::Off) {
            static u64 on_back_faults_reported{};
            const u64 faults = on_back.escapes_total + on_back.demotions_total + on_back.differences_total;
            const bool faults_rose = faults > on_back_faults_reported;
            on_back_faults_reported = faults;
            if (full_form(BackStatsSelection::Group::Engine, BackStatsSelection::Level::Full)) {
                STATS_LINE(Engine, Full, false, "{}", MacroOnBack::FormatMacroOnBack(on_back, ticks_per_us, seconds));
            } else {
                STATS_ALARM_ONLY(faults_rose,
                                 "Macros run on the back (macro_on_back={}): escapes so far {}, demotions so far {}, "
                                 "verify differences so far {} (all must be 0; alarm; {})",
                                 MacroOnBack::ModeName(on_back.mode), on_back.escapes_total, on_back.demotions_total,
                                 on_back.differences_total, NOT_MEASURED);
            }
        }
    }

    {
        const u64 native_bindings = Take(shared.native_ssbo_bindings);
        const u64 native_written = Take(shared.native_ssbo_written_bytes);
        const u64 native_read = Take(shared.native_ssbo_read_bytes);
        const u64 queued = Take(shared.buffer_download_queued_bytes);
        const u64 copied = Take(shared.buffer_download_copied_bytes);
        const u64 native_dispatches = Take(shared.native_dispatches);
        const u64 written_bindings = Take(shared.native_ssbo_written_bindings);
        const u64 read_bindings = Take(shared.native_ssbo_read_bindings);
        // Inventory 7.9.37 (7.9-D23): per draw, so that rounds compare within the same scene.
        const auto per_draw = [&d](u64 value) {
            return d.draws != 0 ? static_cast<double>(value) / static_cast<double>(d.draws) : 0.0;
        };
        const u64 memo_calls = Take(shared.native_storage_memo_calls);
        const u64 memo_hits = Take(shared.native_storage_memo_hits);
        const u64 memo_misses = Take(shared.native_storage_memo_misses);
        const u64 contiguous_walks = Take(shared.device_contiguous_walks);
        const u64 contiguous_changes = Take(shared.contiguous_mapping_changes);
        const u64 contiguous_dropped = Take(shared.contiguous_runs_dropped);
        const u64 contiguous_evicted = Take(shared.contiguous_valid_evicted);
        const u64 contiguous_not_kept = Take(shared.contiguous_walks_not_kept);
        const u64 table_entries = Take(shared.native_table_entry_bindings);
        const u64 table_gpu_written = Take(shared.native_table_entry_gpu_written);
        const u64 wide_dispatches = Take(shared.wide_compute_dispatches);
        const u64 wide_bindings = Take(shared.wide_compute_storage_bindings);
        const u64 wide_nulls = Take(shared.wide_compute_storage_nulls);
        const u64 resolve_hits = Take(shared.storage_resolve_memo_hits);
        const u64 resolve_misses = Take(shared.storage_resolve_memo_misses);
        const u64 uniform_hits = Take(shared.uniform_memo_hits);
        const u64 uniform_misses = Take(shared.uniform_memo_misses);
        const auto mismatch_total = [](BindingMemoKind kind) {
            return binding_memo_mismatches[static_cast<size_t>(kind)].load(std::memory_order_relaxed);
        };
        // The alarm of the line: a memo mismatch since the last report (the counters are process totals, read once here
        // so that the line and its alarm see the same values).
        const u64 mismatch_native = mismatch_total(BindingMemoKind::NativeStorage);
        const u64 mismatch_resolution = mismatch_total(BindingMemoKind::StorageResolution);
        const u64 mismatch_uniform = mismatch_total(BindingMemoKind::Uniform);
        static u64 mismatches_reported{};
        const bool mismatches_rose = mismatch_native + mismatch_resolution + mismatch_uniform > mismatches_reported;
        mismatches_reported = mismatch_native + mismatch_resolution + mismatch_uniform;
        if (!full_form(BackStatsSelection::Group::Storage, BackStatsSelection::Level::Medium)) {
            STATS_ALARM_ONLY(mismatches_rose,
                             "Native storage bindings (7.9.2): memo mismatches so far (every hit checked): native "
                             "storage {}, storage resolution {}, uniform {} (alarm; {})",
                             mismatch_native, mismatch_resolution, mismatch_uniform, NOT_MEASURED);
        }
        // "bound range written/read" is the SIZE of the bound range added at every use (the same buffer bound twice counts
        // twice), not traffic: nothing here says a byte was transferred (that is the "buffer downloads queued" figure).
        STATS_LINE(Storage, Medium, false,
                 "Native storage bindings (7.9.2): {:.0f}/s ({:.0f}/s written, {:.0f}/s read), bound range written {:.2f} MiB/s ({:.1f} KiB per bound binding), "
                 "bound range read {:.2f} MiB/s; clipped so far {}; null so far: unmapped {}, no contiguous run {}, empty range {}, "
                 "table holder null {}, table entry unmapped {}, table entry null {}, slot unmapped {}; "
                 "table entries (7.9.42) {:.0f}/s, of them in GPU-written memory {:.0f}/s; "
                 "dispatches with more than 32 storage buffers (7.9.50) {:.0f}/s, their storage bindings {:.0f}/s, "
                 "of them null {:.0f}/s; "
                 "native dispatches recorded {:.0f}/s; "
                 "buffer downloads queued (post CPU-read filter, before coalescing) {:.2f} MiB/s, "
                 "copied to guest (PopAsyncBuffers) {:.2f} MiB/s; "
                 "binding memos (7.9.37) per draw: native storage calls {:.2f}, hits {:.2f}, misses {:.2f}, "
                 "DeviceContiguousSize walks {:.2f}; storage resolution hits {:.2f}, misses {:.2f}; uniform binds hits "
                 "{:.2f}, misses {:.2f}; DeviceContiguousSize runs (V8.3): dropped by mapping changes {:.0f}/s, mapping "
                 "changes {:.0f}/s, valid runs evicted {:.0f}/s, walks not kept (change in progress) {:.0f}/s; "
                 "uniform bindings unmapped (bound as null) so far {}; "
                 "memo mismatches so far ({}): native storage {}, storage resolution {}, uniform {}",
                 per_s(native_bindings), per_s(written_bindings), per_s(read_bindings),
                 per_s(native_written) / (1024.0 * 1024.0),
                 avg(native_written + native_read, native_bindings) / 1024.0, per_s(native_read) / (1024.0 * 1024.0),
                 native_storage_range_clipped.load(std::memory_order_relaxed),
                 native_storage_null[static_cast<size_t>(NativeStorageNull::Unmapped)].load(std::memory_order_relaxed),
                 native_storage_null[static_cast<size_t>(NativeStorageNull::NoContiguousRun)].load(std::memory_order_relaxed),
                 native_storage_null[static_cast<size_t>(NativeStorageNull::EmptyRange)].load(std::memory_order_relaxed),
                 native_storage_null[static_cast<size_t>(NativeStorageNull::TableHolderNull)].load(std::memory_order_relaxed),
                 native_storage_null[static_cast<size_t>(NativeStorageNull::TableEntryUnmapped)].load(std::memory_order_relaxed),
                 native_storage_null[static_cast<size_t>(NativeStorageNull::TableEntryNull)].load(std::memory_order_relaxed),
                 native_storage_null[static_cast<size_t>(NativeStorageNull::SlotUnmapped)].load(std::memory_order_relaxed),
                 per_s(table_entries), per_s(table_gpu_written),
                 per_s(wide_dispatches), per_s(wide_bindings), per_s(wide_nulls),
                 per_s(native_dispatches),
                 per_s(queued) / (1024.0 * 1024.0), per_s(copied) / (1024.0 * 1024.0),
                 per_draw(memo_calls), per_draw(memo_hits), per_draw(memo_misses), per_draw(contiguous_walks),
                 per_draw(resolve_hits), per_draw(resolve_misses), per_draw(uniform_hits), per_draw(uniform_misses),
                 per_s(contiguous_dropped), per_s(contiguous_changes), per_s(contiguous_evicted),
                 per_s(contiguous_not_kept),
                 uniform_binding_unmapped.load(std::memory_order_relaxed),
                 VerifyBindingMemos() ? "every hit checked" : "hits not checked, EDEN_BACK_THREAD_STATS=...,verify checks them",
                 mismatch_native, mismatch_resolution, mismatch_uniform);
    }

    {
        // V10.3 item 2 (docs/speed-round.md): what the fast uniform path copies, and why the uniform memo of the line
        // above misses. Outside that line's block: tools/storage-cache-harness extracts the block as it is.
        DrawPathStats::UniformTotals uniform_totals;
        uniform_totals.draws = d.draws;
        uniform_totals.fast_calls = d.uniform_fast_calls;
        uniform_totals.fast_bytes = d.uniform_fast_bytes;
        uniform_totals.root_calls = d.uniform_root_calls;
        uniform_totals.root_bytes = d.uniform_root_bytes;
        DrawPathStats::TakeMisses(shared.uniform_misses, uniform_totals);
        STATS_LINE(Storage, Full, false, "{}", DrawPathStats::FormatUniform(uniform_totals));
    }

    // docs/unified-memory-plan.md 4.2 (UM-1): the table and the counters are the draw thread's, taken here with the line
    // (a drain takes them too, so that no window starts with the last game's counts).
    {
        const UnifiedMemory::Totals um = unified_memory.Take();
        STATS_LINE(Storage, Full, false, "{}",
                   UnifiedMemory::Format(um, d.draws, seconds, unified_memory.UniformAlignment(),
                                         unified_memory.StorageAlignment()));
    }

    // docs/native-shader-gaps.md S16.44: volume of the compute_write_order barriers, recorded on the draw thread.
    STATS_LINE(Storage, Medium, false,
             "Compute write order (S16.44): compute-to-graphics barriers recorded {:.0f}/s; indirect dispatches recorded "
             "{:.0f}/s; WaitForIdle calls {:.0f}/s",
             per_s(Take(shared.compute_to_graphics_barriers)), per_s(Take(shared.indirect_dispatches)),
             per_s(Take(shared.wait_for_idle_calls)));
    {
        // The guard of the line ("expected 0"): native bindings through several physical ranges in the window.
        const u64 multi_range = Take(shared.native_ssbo_multi_range);
        if (!full_form(BackStatsSelection::Group::Storage, BackStatsSelection::Level::Full)) {
            STATS_ALARM_ONLY(multi_range != 0,
                             "Native storage windows (7.9.19): native bindings through several physical ranges, where no "
                             "window applies (guard, expected 0) {:.0f}/s (alarm; {})",
                             per_s(multi_range), NOT_MEASURED);
        }
        STATS_LINE(Storage, Full, false,
                 "Native storage windows (7.9.19): written bindings mark {:.2f} MiB/s (bound and not marked is "
                 "'written' of the line above minus this); synchronizations of the part past the window {:.0f}/s (at "
                 "most one per buffer range and frame); skipped because that part was not synchronized on the use "
                 "{:.0f}/s, {:.2f} MiB/s; native bindings through several physical ranges, where no window applies "
                 "(guard, expected 0; other than 0 means diverging contiguity criteria or an old non-native binding) "
                 "{:.0f}/s; written compute bindings (7.9.26) marked by their proven write extent {:.0f}/s, {:.2f} "
                 "MiB/s, marked by the window for no proven extent {:.0f}/s, for an extent the dispatch does not "
                 "resolve {:.0f}/s; written bindings whose use synchronizes the mark past the window "
                 "(docs/gpu-produced-data-plan.md 15.25 item 2) {:.0f}/s, {:.2f} MiB/s",
                 per_s(Take(shared.native_ssbo_marked_bytes)) / (1024.0 * 1024.0),
                 per_s(Take(shared.native_ssbo_far_syncs)), per_s(Take(shared.native_ssbo_skipped_syncs)),
                 per_s(Take(shared.native_ssbo_skipped_bytes)) / (1024.0 * 1024.0),
                 per_s(multi_range), per_s(Take(shared.native_ssbo_extent_marks)),
                 per_s(Take(shared.native_ssbo_extent_marked_bytes)) / (1024.0 * 1024.0),
                 per_s(Take(shared.native_ssbo_extent_unproven)), per_s(Take(shared.native_ssbo_extent_unresolved)),
                 per_s(Take(shared.native_ssbo_mark_syncs)),
                 per_s(Take(shared.native_ssbo_mark_sync_bytes)) / (1024.0 * 1024.0));
    }
    STATS_LINE(Queries, Medium, false,
             "Sample segments (7.5.32): reports {:.0f}/s; packets from a synchronization {:.0f}/s, from a full "
             "report list {:.0f}/s, from a crossing report region {:.0f}/s, from a reset (the packet was at its 256 steps) {:.0f}/s, from the 256-step limit {:.0f}/s, from the bank block "
             "{:.0f}/s; resets that became a zeroing step {:.0f}/s, resets on a tail already zeroed {:.0f}/s; drains with the ring full {:.0f}/s, after the 256-step seal {:.0f}/s, before a report or "
             "a reset {:.0f}/s, in the bank block {:.0f}/s; PrepareCounter {:.0f} us/s; copies with the wait {:.0f}/s, "
             "without it {:.0f}/s (query_copy_wait)",
             per_s(Take(shared.sample_reports)), per_s(Take(shared.sample_packets_sync)),
             per_s(Take(shared.sample_packets_reports_full)), per_s(Take(shared.sample_packets_overlap)),
             per_s(Take(shared.sample_packets_reset)),
             per_s(Take(shared.sample_packets_pressure)), per_s(Take(shared.sample_packets_banks)),
             per_s(Take(shared.sample_resets_zeroed)), per_s(Take(shared.sample_resets_already_zero)),
             per_s(Take(shared.sample_drains_budget)), per_s(Take(shared.sample_drains_after_seal)),
             per_s(Take(shared.sample_drains_report)), per_s(Take(shared.sample_drains_banks)),
             us_per_s(Take(shared.sample_prepare)), per_s(Take(shared.sample_copies_waited)),
             per_s(Take(shared.sample_copies_unwaited)));

    const auto wait_text = [&](const char* name, WaitCounters& counters) {
        const u64 count = Take(counters.count);
        const u64 ticks = Take(counters.ticks);
        const u64 in_lock = Take(counters.ticks_in_draw_lock);
        const u64 queue_sum = Take(counters.queue_sum);
        const u64 queue_max = Take(counters.queue_max);
        const u64 retained = Take(counters.retained);
        return fmt::format("{} {:.1f}/s {:.0f} us/s (in draw lock {:.0f} us/s, queue avg {:.1f} max "
                           "{}, producer retained {:.0f}%)",
                           name, per_s(count), us_per_s(ticks), us_per_s(in_lock),
                           avg(queue_sum, count), queue_max,
                           count != 0 ? static_cast<double>(retained) * 100.0 /
                                            static_cast<double>(count)
                                      : 0.0);
    };
    const std::string finish = wait_text("Finish", shared.finish);
    const std::string wait_worker = wait_text("WaitWorker", shared.wait_worker);
    const std::string wait_tick = wait_text("Wait(tick, also inside Finish)", shared.wait_tick);
    const std::string wait_tick_other = wait_text("Wait(tick) on other threads", shared.wait_tick_other);
    STATS_LINE(Perf, Basic, false, "Back thread waits: {}; {}; {}; {}", finish, wait_worker, wait_tick,
             wait_tick_other);
    // docs/draw-path-plan.md 13 (GW): the waits for the host GPU off the draw thread by origin, and the guest threads in
    // WaitForSyncOperation by core. Taken every window, printed only with the line.
    STATS_LINE(Held, Full, false, "{}",
               GpuWaitOrigins::FormatGpuWaits(GpuWaitOrigins::Take(shared.gpu_waits), seconds, ticks_per_us));

    const u64 worker_busy = Take(shared.worker_busy);
    const u64 worker_idle = Take(shared.worker_idle);
    const u64 chunks = Take(shared.worker_chunks);
    const u64 age_max = Take(shared.worker_age_max);
    const u64 submits = Take(shared.submits);
    const u64 submit_latency = Take(shared.submit_latency);
    const u64 submit_latency_max = Take(shared.submit_latency_max);
    const u64 dispatches = Take(shared.dispatches);
    const u64 dispatch_queue_sum = Take(shared.dispatch_queue_sum);
    const u64 dispatch_queue_max = Take(shared.dispatch_queue_max);
    const u64 flushes_skipped = Take(shared.flushes_skipped);
    STATS_LINE(Perf, Basic, false,
             "Vulkan worker: busy {:.1f}% (idle {:.1f}%), {:.0f} chunks/s, queue at dispatch avg "
             "{:.2f} max {}, oldest command age max {} frames; {:.0f} submits/s, record to submit "
             "avg {:.0f} us max {:.0f} us; {:.0f} empty flushes skipped/s",
             pct(worker_busy), pct(worker_idle), per_s(chunks), avg(dispatch_queue_sum, dispatches),
             dispatch_queue_max, age_max, per_s(submits),
             submits != 0 ? static_cast<double>(submit_latency) / ticks_per_us /
                                static_cast<double>(submits)
                          : 0.0,
             static_cast<double>(submit_latency_max) / ticks_per_us, per_s(flushes_skipped));

    // 3.38: the cache lock timers run while the medium "Cache locks" line prints (or the full line by guest core); the
    // texts are made, and the counters taken, with the line that prints them.
    const auto lock_text = [&](const char* name, LockCounters& counters) {
        const u64 count = Take(counters.count);
        const u64 ticks = Take(counters.ticks);
        return fmt::format("{} {:.0f}/s waiting {:.0f} us/s", name, per_s(count), us_per_s(ticks));
    };
    // docs/draw-path-plan.md 11.1: the same two buckets by guest core, in the order of the cores and then the threads that
    // are not one.
    const auto core_locks = [&] {
        std::string text;
        for (size_t core = 0; core < shared.core_locks.size(); ++core) {
            const u64 write_count = Take(shared.core_locks[core][0].count);
            const u64 write_ticks = Take(shared.core_locks[core][0].ticks);
            const u64 other_count = Take(shared.core_locks[core][1].count);
            const u64 other_ticks = Take(shared.core_locks[core][1].ticks);
            text += fmt::format("{}{} {:.0f}/s {:.0f} us/s | {:.0f}/s {:.0f} us/s", text.empty() ? "" : "; ",
                                core < Core::Hardware::NUM_CPU_CORES ? fmt::format("core {}", core)
                                                                     : std::string{"other threads"},
                                per_s(write_count), us_per_s(write_ticks), per_s(other_count), us_per_s(other_ticks));
        }
        return text;
    };
    // docs/draw-path-plan.md 11.3: taken every window, printed only with the line.
    const u64 mirror_hits = Take(shared.held_mirror_hits);
    const u64 verify_checks = Take(shared.held_verify_checks);
    const u64 verify_disagree = Take(shared.held_verify_disagree);
    // 3.38: counted by caller while the medium line prints; made and taken with it.
    const auto drain_sites = [&] {
        std::string text;
        for (size_t site = 0; site < DRAIN_NAMES.size(); ++site) {
            const u64 count = Take(shared.drain_sites[site].count);
            const u64 ticks = Take(shared.drain_sites[site].ticks);
            if (count != 0) {
                text += fmt::format("{}{} {:.0f}/s {:.0f} us/s", text.empty() ? "" : ", ", DRAIN_NAMES[site],
                                    per_s(count), us_per_s(ticks));
            }
        }
        return text.empty() ? std::string{"none"} : text;
    };
    const u64 acquire_ready = Take(shared.acquire_ready);
    const u64 acquire_after_fences = Take(shared.acquire_ready_after_fences);
    const u64 acquire_suspended = Take(shared.acquire_suspended);
    const u64 acquire_fence_ticks = Take(shared.acquire_fence_ticks);
    const u64 op_equal = Take(shared.acquire_ops[0]);
    const u64 op_gequal = Take(shared.acquire_ops[1]);
    const u64 op_mask = Take(shared.acquire_ops[2]);
    const u64 acquire_idle_forced = Take(shared.acquire_idle_forced);
    const u64 acquire_idle_force_ticks = Take(shared.acquire_idle_force_ticks);
    const u64 acquire_idle_as_quiet = Take(shared.acquire_idle_as_quiet);
    STATS_LINE(Split, Medium, false,
             "Split drains by caller (count/s, front waiting): {}. Native acquires: ready {:.0f}/s, "
             "ready after releasing fences {:.0f}/s, suspended {:.0f}/s; releasing fences {:.0f} us/s; ops equal "
             "{:.0f}/s, gequal {:.0f}/s, mask {:.0f}/s. Acquires ready after the drain, by the last "
             "release there: puller {:.0f}/s, DMA {:.0f}/s, compute QMD {:.0f}/s, compute QMD add "
             "{:.0f}/s, 3D report {:.0f}/s, unknown {:.0f}/s. Suspended native acquires on an idle turn "
             "(V1.2): forced fence waits {:.0f}/s, {:.0f} us/s; unmet acquires with idle in effect as quiet (no read "
             "traps on the channel, 32.202) {:.0f}/s",
             drain_sites(), per_s(acquire_ready),
             per_s(acquire_after_fences), per_s(acquire_suspended), us_per_s(acquire_fence_ticks),
             per_s(op_equal), per_s(op_gequal),
             per_s(op_mask),
             per_s(Take(shared.acquire_release_source[ReleasePuller])),
             per_s(Take(shared.acquire_release_source[ReleaseDma])),
             per_s(Take(shared.acquire_release_source[ReleaseQmd])),
             per_s(Take(shared.acquire_release_source[ReleaseQmdAdd])),
             per_s(Take(shared.acquire_release_source[Release3D])),
             per_s(Take(shared.acquire_release_source[ReleaseUnknown])), per_s(acquire_idle_forced),
             us_per_s(acquire_idle_force_ticks), per_s(acquire_idle_as_quiet));
    // SL-1 (docs/critical-path-study.md 8.6): only front_wake=event moves these.
    const u64 front_wake_slices_woken = Take(shared.front_wake_poll_woken);
    const u64 front_wake_slices = Take(shared.front_wake_poll_slices) + front_wake_slices_woken;
    const u64 front_wake_sleeps_woken = Take(shared.front_wake_sleep_woken);
    const u64 front_wake_sleeps = Take(shared.front_wake_sleep_timeouts) + front_wake_sleeps_woken;
    // Counted by FrontWake in any mode and at any level: taken every window.
    const u64 notified_command =
        VideoCommon::FrontWake::SessionEvent().TakeNotified(VideoCommon::FrontWake::Origin::Command);
    const u64 notified_latch = VideoCommon::FrontWake::SessionEvent().TakeNotified(VideoCommon::FrontWake::Origin::Latch);
    STATS_LINE(Split, Medium, false,
               "Front wake (SL-1, front_wake={}): poll slices {:.0f}/s ({:.0f}/s woken), sleeps {:.0f}/s ({:.0f}/s "
               "woken); notified by a new command {:.0f}/s, by a landed write on a waited word {:.0f}/s",
               "event",
               per_s(front_wake_slices), per_s(front_wake_slices_woken), per_s(front_wake_sleeps),
               per_s(front_wake_sleeps_woken),
               per_s(notified_command), per_s(notified_latch));
    // SL-2 (docs/critical-path-study.md 8.6; release_landing=at-once, always since E1-B): the reports a deferred publication
    // dropped.
    STATS_LINE(Split, Medium, false,
               "Release landing (SL-2, release_landing=at-once): deferred reports dropped by the publication: address "
               "invalidated {:.0f}/s, a newer report won {:.0f}/s",
               per_s(Take(shared.report_dropped_invalidated)), per_s(Take(shared.report_dropped_suppressed)));
    // docs/draw-path-plan.md 32.182 (native_read_back=trap and the modes after it): printed only with a trap mode;
    // taken every window. The fence downloads count in any mode, for the control arm too (printed with the policy).
    {
        const auto mib = [seconds](u64 bytes) { return static_cast<double>(bytes) / (1024.0 * 1024.0) / seconds; };
        const u64 parts = Take(shared.read_trap_parts_armed);
        const u64 armed_bytes = Take(shared.read_trap_bytes_armed);
        const u64 core_arms = Take(shared.read_trap_core_arms);
        const u64 protected_pages = Take(shared.read_trap_pages_protected);
        const u64 disarmed = Take(shared.read_trap_pages_disarmed);
        const u64 area_drops = Take(shared.read_trap_area_drops);
        const u64 outside = Take(shared.read_trap_arm_outside);
        const u64 reads = Take(shared.read_back_reads);
        const u64 wait_ticks = Take(shared.read_back_wait_ticks);
        const u64 downloads = Take(shared.read_back_downloads);
        const u64 read_bytes = Take(shared.read_back_bytes);
        const u64 batch_bytes = Take(shared.read_back_batch_bytes);
        const u64 fence_batches = Take(shared.fence_download_batches);
        const u64 fence_bytes = Take(shared.fence_download_bytes);
        if (const auto read_back = Core::Policy::Session().native_read_back;
            read_back != Core::Policy::NativeReadBack::Fence) {
            STATS_LINE(Storage, Medium, false,
                       "Read back (native_read_back={}): traps armed {:.0f}/s ({:.2f} MiB/s of pages), core arms {:.0f}/s "
                       "(read areas dropped {:.0f}/s, outside the address space {:.0f}/s), pages protected {:.0f}/s and "
                       "disarmed {:.0f}/s; guest reads that flushed {:.0f}/s, waiting {:.0f} us each on average ({:.1f} "
                       "ms/s); downloads for reads {:.0f}/s, {:.2f} MiB/s, with the pages read before {:.2f} MiB/s; "
                       "downloads at fences {:.0f}/s, {:.2f} MiB/s",
                       Core::Policy::NativeReadBackName(read_back), per_s(parts), mib(armed_bytes), per_s(core_arms),
                       per_s(area_drops), per_s(outside), per_s(protected_pages), per_s(disarmed), per_s(reads),
                       reads != 0 ? static_cast<double>(wait_ticks) / ticks_per_us / static_cast<double>(reads) : 0.0,
                       static_cast<double>(wait_ticks) / ticks_per_us / 1000.0 / seconds, per_s(downloads),
                       mib(read_bytes), mib(batch_bytes), per_s(fence_batches), mib(fence_bytes));
        }
        // docs/critical-path-study.md 10.159 SB2-B2: taken every window; printed only when a GPU write met a fence copy in
        // flight (any mode, any channel).
        const u64 rewrite_bytes = Take(shared.fence_rewrite_bytes);
        const u64 rewrite_kept_bytes = Take(shared.fence_rewrite_kept_bytes);
        if (rewrite_bytes != 0 || rewrite_kept_bytes != 0) {
            STATS_LINE(Storage, Medium, false,
                       "Fence rewrites (SB2-B2): GPU writes over fence copies in flight {:.2f} MiB/s; left GPU-written when "
                       "their copy landed {:.2f} MiB/s",
                       mib(rewrite_bytes), mib(rewrite_kept_bytes));
        }
        // docs/critical-path-study.md 10.152 SB2: taken every window; printed with download_lots=positional, or when a
        // "must be 0" counter is not.
        const u64 lots_pending_adds = Take(shared.download_lots_pending_adds);
        const u64 lots_back_folds = Take(shared.download_lots_back_folds);
        const u64 lots_taken = Take(shared.download_lots_taken);
        const u64 lots_later_bytes = Take(shared.download_lots_later_bytes);
        const u64 lots_slot_refusals = Take(shared.download_lots_slot_refusals);
        const u64 lots_left_played = Take(shared.download_lots_left_played);
        if (Core::Policy::Session().download_lots == Core::Policy::DownloadLots::Positional || lots_slot_refusals != 0 ||
            lots_left_played != 0) {
            STATS_LINE(Storage, Medium, lots_slot_refusals != 0 || lots_left_played != 0,
                       "Download lots (download_lots={}): additions waiting in a packet's lot {:.0f}/s; lots folded by "
                       "the back {:.0f}/s, taken by commits and early copies {:.0f}/s; later writes over a copy just "
                       "recorded {:.2f} MiB/s; must be 0: slot refusals {}, played lots left by a commit {}",
                       Core::Policy::Session().download_lots == Core::Policy::DownloadLots::Positional ? "positional"
                                                                                                       : "direct",
                       per_s(lots_pending_adds), per_s(lots_back_folds), per_s(lots_taken), mib(lots_later_bytes),
                       lots_slot_refusals, lots_left_played);
        }
        // docs/critical-path-study.md 10.152 SB3: taken every window; printed with submit_in_packet=on, or when the "must
        // be 0" counter is not.
        {
            namespace SIP = VideoCommon::SubmitInPacket;
            auto& sip = SIP::counters;
            const u64 sip_counter_drains = Take(sip.submits[static_cast<std::size_t>(SIP::Reason::SamplesCounterDrain)]);
            // FN2 (posted_fence=post): a fence's queue inside a posted packet; named only when there was one.
            const u64 sip_fences = Take(sip.submits[static_cast<std::size_t>(SIP::Reason::Fence)]);
            const std::string sip_fence_part =
                sip_fences == 0 ? std::string{}
                                : fmt::format(", {} {} ({:.1f}/s)", SIP::REASON_NAMES[static_cast<std::size_t>(SIP::Reason::Fence)],
                                              sip_fences, per_s(sip_fences));
            const u64 sip_recorded_open = Take(sip.recorded_open);
            const u64 sip_recorded_submitted = Take(sip.recorded_submitted);
            const u64 sip_stamped = Take(sip.stamped);
            const u64 sip_invalid = Take(sip.invalid);
            const bool sip_on = Core::Policy::Session().submit_in_packet == Core::Policy::SubmitInPacket::On;
            if (sip_on || sip_invalid != 0 || sip_fences != 0) {
                STATS_LINE(Split, Medium, sip_invalid != 0,
                           "Submit in packet (submit_in_packet={}): submissions inside a packet by reason: {} {} "
                           "({:.1f}/s){}; waits for a recording tick: open, submitted first {}, already submitted {}; "
                           "stamped, through the cap {}; must be 0: recording ticks past the open tick {}",
                           sip_on ? "on" : "off", SIP::REASON_NAMES[static_cast<std::size_t>(SIP::Reason::SamplesCounterDrain)],
                           sip_counter_drains, per_s(sip_counter_drains), sip_fence_part, sip_recorded_open, sip_recorded_submitted,
                           sip_stamped, sip_invalid);
            }
        }
        // docs/draw-path-plan.md 32.186: where a read's wait goes, on average per read that flushed.
        const u64 queue_ticks = Take(shared.read_back_queue_ticks);
        const u64 op_ticks = Take(shared.read_back_op_ticks);
        const u64 host_ticks = Take(shared.read_back_host_ticks);
        const u64 wake_ticks = Take(shared.read_back_wake_ticks);
        const u64 flushes = Take(shared.read_back_flushes);
        const u64 finishes = Take(shared.read_back_finishes);
        const u64 buffer_groups = Take(shared.read_back_buffer_groups);
        const u64 async_reads = Take(shared.read_back_async_reads);
        const u64 landed_bytes = Take(shared.read_back_landed_bytes);
        const u64 replaced_bytes = Take(shared.read_back_replaced_bytes);
        const u64 over_held = Take(shared.read_back_landed_over_held);
        const u64 over_held_bytes = Take(shared.read_back_landed_over_held_bytes);
        const u64 pending_landed = Take(shared.read_back_landed_pending_apply);
        const u64 pending_landed_bytes = Take(shared.read_back_landed_pending_apply_bytes);
        const u64 raced = Take(shared.read_back_raced_after_check);
        const u64 raced_bytes = Take(shared.read_back_raced_after_check_bytes);
        const u64 gather_during = Take(shared.read_back_gather_during);
        const u64 gather_during_bytes = Take(shared.read_back_gather_during_bytes);
        if (const auto read_back = Core::Policy::Session().native_read_back;
            read_back != Core::Policy::NativeReadBack::Fence) {
            const auto per_read = [&](u64 ticks) {
                return reads != 0 ? static_cast<double>(ticks) / ticks_per_us / static_cast<double>(reads) : 0.0;
            };
            STATS_LINE(Storage, Medium, false,
                       "Read back wait (native_read_back={}): per read that flushed, queue to the sync operation {:.0f} "
                       "us, operation without the host GPU {:.0f} us, host GPU {:.0f} us, wake {:.0f} us; read downloads "
                       "{:.0f}/s with {:.2f} Finish and {:.2f} buffer copies each; reads served in flight {:.0f}/s, landed "
                       "by the reader {:.2f} MiB/s, replaced before landing {:.2f} MiB/s; landings over held CPU writes "
                       "{} ({} bytes); landings over writes a Gather took and the caches did not apply {} ({} bytes); raced "
                       "after check {} ({} bytes); gather during landing {} ({} bytes)",
                       Core::Policy::NativeReadBackName(read_back), per_read(queue_ticks), per_read(op_ticks),
                       per_read(host_ticks), per_read(wake_ticks), per_s(flushes),
                       flushes != 0 ? static_cast<double>(finishes) / static_cast<double>(flushes) : 0.0,
                       flushes != 0 ? static_cast<double>(buffer_groups) / static_cast<double>(flushes) : 0.0,
                       per_s(async_reads), mib(landed_bytes), mib(replaced_bytes), over_held, over_held_bytes,
                       pending_landed, pending_landed_bytes, raced, raced_bytes, gather_during, gather_during_bytes);
        }
        // docs/draw-path-plan.md 32.188 (trap-early): what the early copies did, and the staging they held.
        const u64 early_entries = Take(shared.read_early_entries);
        const u64 early_bytes = Take(shared.read_early_bytes);
        const u64 early_dropped = Take(shared.read_early_dropped);
        const u64 early_dropped_bytes = Take(shared.read_early_dropped_bytes);
        const u64 landed_now = Take(shared.read_early_served_landed_now);
        const u64 landed_before = Take(shared.read_early_served_landed_before);
        const u64 in_flight = Take(shared.read_early_served_in_flight);
        const u64 read_entry = Take(shared.read_early_served_read_entry);
        const u64 missed = Take(shared.read_early_missed);
        const u64 late_submits = Take(shared.read_early_late_submits);
        const u64 early_landed_bytes = Take(shared.read_early_landed_bytes);
        const u64 staging_max = Take(shared.read_back_staging_max);
        const u64 entries_max = Take(shared.read_back_entries_max);
        const u64 checked = Take(shared.read_early_checked);
        const u64 checked_bytes = Take(shared.read_early_checked_bytes);
        const u64 differ_bytes = Take(shared.read_early_check_differ_bytes);
        const u64 differ_reads = Take(shared.read_early_check_differ_reads);
        const u64 flush_skipped = Take(shared.read_early_flush_skipped);
        const u64 dropped_over_held = Take(shared.read_early_dropped_over_held);
        const u64 dropped_over_held_bytes = Take(shared.read_early_dropped_over_held_bytes);
        const u64 dropped_pending = Take(shared.read_early_dropped_pending_apply);
        const u64 dropped_pending_bytes = Take(shared.read_early_dropped_pending_apply_bytes);
        const u64 dropped_queue_full = Take(shared.read_early_dropped_queue_full);
        const u64 dropped_over_bytes = Take(shared.read_early_dropped_over_bytes);
        if (const auto read_back = Core::Policy::Session().native_read_back;
            Core::Policy::NativeReadBackEarly(read_back)) {
            STATS_LINE(Storage, Medium, false,
                       "Read back early (native_read_back={}): early copies {:.0f}/s, {:.2f} MiB/s, dropped by the bound "
                       "{:.0f}/s ({:.2f} MiB/s), landed {:.2f} MiB/s; reads served by bytes landed at the read {:.0f}/s, "
                       "landed before {:.0f}/s, an early copy in flight {:.0f}/s, an earlier read's download in flight "
                       "{:.0f}/s, missed (a copy of their own) {:.0f}/s, early ticks submitted by a read {:.0f}/s; staging "
                       "in flight high-water {:.2f} MiB in {} entries; checked reads {:.0f}/s ({:.2f} MiB/s), differing "
                       "{} reads, {} bytes; early-copy flushes skipped by diag_ceiling {:.0f}/s; early copies dropped "
                       "over held CPU writes {} ({} bytes), over writes a Gather took and the caches did not apply {} "
                       "({} bytes)",
                       Core::Policy::NativeReadBackName(read_back), per_s(early_entries), mib(early_bytes),
                       per_s(early_dropped), mib(early_dropped_bytes), mib(early_landed_bytes), per_s(landed_now),
                       per_s(landed_before), per_s(in_flight), per_s(read_entry), per_s(missed), per_s(late_submits),
                       static_cast<double>(staging_max) / (1024.0 * 1024.0), entries_max, per_s(checked),
                       mib(checked_bytes), differ_reads, differ_bytes, per_s(flush_skipped), dropped_over_held,
                       dropped_over_held_bytes, dropped_pending, dropped_pending_bytes);
            if (dropped_queue_full + dropped_over_bytes != 0) {
                // EDEN_EARLY_LAND_FIRST=1 only (the counters stay zero otherwise): the drops above, told apart.
                STATS_LINE(Storage, Medium, false,
                           "Read back early drops (EDEN_EARLY_LAND_FIRST=1): by a full queue {:.0f}/s, by the "
                           "frame's bytes {:.0f}/s",
                           per_s(dropped_queue_full), per_s(dropped_over_bytes));
            }
        }
        // docs/critical-path-study.md 10.163 item 2 (LR1): printed only with read_landing=batch; taken every window.
        const u64 landing_batches = Take(shared.read_landing_batches);
        const u64 landing_entries = Take(shared.read_landing_entries);
        const u64 landing_entries_max = Take(shared.read_landing_entries_max);
        const u64 landing_photos = Take(shared.read_landing_photos);
        const u64 landing_held = Take(shared.read_landing_held);
        const u64 landing_held_max = Take(shared.read_landing_held_max);
        const u64 landing_ticks = Take(shared.read_landing_ticks);
        const u64 landing_ticks_max = Take(shared.read_landing_ticks_max);
        const u64 dropped_for_batch = Take(shared.read_early_dropped_for_batch);
        const u64 dropped_for_batch_bytes = Take(shared.read_early_dropped_for_batch_bytes);
        if (Core::Policy::Session().read_landing == Core::Policy::ReadLanding::Batch) {
            const auto each = [](u64 sum, u64 count) {
                return count != 0 ? static_cast<double>(sum) / static_cast<double>(count) : 0.0;
            };
            STATS_LINE(Storage, Medium, false,
                       "Read landing (read_landing=batch): batches {:.0f}/s with {:.2f} entries each (most {}); photos "
                       "of the held CPU writes {:.0f}/s with {:.1f} runs each (most {}); {:.1f} us per batch (longest "
                       "{:.1f} us), {:.2f} ms/s; early copies dropped for the batch {} ({} bytes)",
                       per_s(landing_batches), each(landing_entries, landing_batches), landing_entries_max,
                       per_s(landing_photos), each(landing_held, landing_photos), landing_held_max,
                       each(landing_ticks, landing_batches) / ticks_per_us,
                       static_cast<double>(landing_ticks_max) / ticks_per_us,
                       static_cast<double>(landing_ticks) / ticks_per_us / 1000.0 / seconds, dropped_for_batch,
                       dropped_for_batch_bytes);
        }
    }
    // docs/critical-path-study.md 10.164 (GR1): printed while a process runs guest_read_protection=verify, or when a
    // "must be 0" counter is not; taken every window.
    {
        const u64 buffer_pages = Take(shared.grp_buffer_pages_armed);
        const u64 image_pages = Take(shared.grp_image_pages_armed);
        const u64 image_transitions = Take(shared.grp_image_transitions);
        const u64 read_disarmed = Take(shared.grp_read_pages_disarmed);
        const u64 area_disarms = Take(shared.grp_area_disarms);
        const u64 area_pages = Take(shared.grp_area_pages_disarmed);
        const u64 area_refused = Take(shared.grp_area_refused);
        const u64 cleared = Take(shared.grp_pages_cleared);
        const u64 compared = Take(shared.grp_compared);
        const u64 found_image = Take(shared.grp_found_image);
        const u64 found_buffer = Take(shared.grp_found_buffer);
        const u64 found_beside = Take(shared.grp_found_beside);
        const u64 disagree_image = Take(shared.grp_disagree_image);
        const u64 disagree_buffer = Take(shared.grp_disagree_buffer);
        const u64 arms_dropped = Take(shared.grp_image_arms_dropped);
        const u64 armed_during = Take(shared.grp_armed_during);
        const bool alarm = disagree_image != 0 || disagree_buffer != 0 || arms_dropped != 0;
        if (!full_form(BackStatsSelection::Group::Storage, BackStatsSelection::Level::Medium)) {
            // 3.38: the other fields are measured at the medium storage level only; below it the alarm says its own.
            STATS_ALARM_ONLY(alarm,
                             "Guest read protection (guest_read_protection=verify, critical-path-study 10.164): must be "
                             "0: disagree {} (image {}, buffer {}), image arms dropped {} (alarm; {})",
                             disagree_image + disagree_buffer, disagree_image, disagree_buffer, arms_dropped,
                             NOT_MEASURED);
        } else if (shared.guest_read_verify_active.load(std::memory_order_relaxed) || alarm) {
            STATS_LINE(Storage, Medium, alarm,
                       "Guest read protection (guest_read_protection=verify, critical-path-study 10.164): pages armed "
                       "in shadow by buffers {:.0f}/s, by images {:.0f}/s ({:.0f} images became GPU-modified/s); "
                       "disarmed by reads {:.0f}/s, by handed-back areas {:.0f}/s ({:.0f} runs/s, {:.0f}/s refused by an "
                       "arm since), left by uncache or unmap {:.0f}/s; flush areas compared {:.0f}/s, found an image "
                       "{:.0f}/s, buffer bytes on the read {:.0f}/s, only beside it {:.0f}/s, armed while the read flushed "
                       "{}; must be 0: disagree {} "
                       "(image {}, buffer {}), image arms dropped {} (slow reads: Guest callbacks by core)",
                       per_s(buffer_pages), per_s(image_pages), per_s(image_transitions), per_s(read_disarmed),
                       per_s(area_pages), per_s(area_disarms), per_s(area_refused), per_s(cleared), per_s(compared),
                       per_s(found_image), per_s(found_buffer), per_s(found_beside), armed_during,
                       disagree_image + disagree_buffer,
                       disagree_image, disagree_buffer, arms_dropped);
        }
    }
    // SL-3 (docs/critical-path-study.md 8.6): only acquire_equal=latched moves these.
    STATS_LINE(Split, Medium, false,
               "Acquire equal (SL-3, acquire_equal={}): polls resumed by the latch {:.0f}/s, polls that waited {:.0f}/s, "
               "valve drains {:.0f}/s; fresh acquires answered by the published word and memory {:.0f}/s, fresh ones where "
               "memory disagreed {:.0f}/s",
               Core::Policy::Session().acquire_equal_latched ? "latched" : "drain",
               per_s(Take(shared.acquire_equal_latch_resumed)), per_s(Take(shared.acquire_equal_poll_waits)),
               per_s(Take(shared.acquire_equal_valve_drains)), per_s(Take(shared.acquire_equal_fresh_answered)),
               per_s(Take(shared.acquire_equal_fresh_memory_differs)));
    {
        // SL-4 (docs/critical-path-study.md 8.6): front_release_notes=all moves the notes; the acquires met by a queued
        // release count in any mode. Taken every window.
        const std::string front_release_notes = Tegra::Engines::FrontReleaseNotes::Format(true, seconds);
        STATS_LINE(Split, Medium, false, "{}", front_release_notes);
    }
    // XP-3 (docs/draw-path-plan.md 32.136, 32.140): only render_thread=on moves these. The capture's stream reads are
    // counted by the render view at any level: taken every window.
    const u64 capture_hits = VideoCommon::RenderView::capture_stream_hits.exchange(0, std::memory_order_relaxed);
    const u64 capture_sorts = VideoCommon::RenderView::capture_stream_sorts.exchange(0, std::memory_order_relaxed);
    STATS_LINE(Split, Medium, false,
               "Render thread packets (XP-3, render_thread={}): view updates with the shader stages whole {:.0f}/s, as "
               "changed constant buffer bindings {:.0f}/s ({:.0f} bindings/s); handle words read in stream order {:.0f}/s, "
               "captures sorted on R for a read out of order {:.0f}/s; inline uploads without a catch-up {:.0f}/s, caught "
               "up {:.0f}/s; dispatches posted {:.0f}/s, on E {:.0f}/s",
               Core::Policy::Session().render_thread == Core::Policy::RenderThread::On ? "on" : "other",
               per_s(Take(shared.xp3_view_stages_whole)), per_s(Take(shared.xp3_view_stages_delta)),
               per_s(Take(shared.xp3_view_cbuf_changes)),
               per_s(capture_hits), per_s(capture_sorts),
               per_s(Take(shared.xp3_inline_without_catch_up)), per_s(Take(shared.xp3_inline_caught_up)),
               per_s(Take(shared.xp3_dispatch_posted)), per_s(Take(shared.xp3_dispatch_on_e)));
    // docs/draw-path-plan.md 32.199 (inline_upload_runs): its alarm is a run over two pages or held words a new upload
    // dropped (must be 0).
    {
        const InlineUploadRuns::Totals runs = InlineUploadRuns::Take(shared.inline_upload_runs);
        STATS_LINE(Split, Medium, runs.Alarm(), "{}", InlineUploadRuns::Format(runs, seconds, InlineUploadRuns::Mode::Run));
    }
    {
        const auto ms_per_s = [&](u64 ticks) { return us_per_s(ticks) / 1000.0; };
        // NAF-M (docs/draw-path-plan.md 32.131): where the time of a forced wait goes, from the front and the fence thread:
        // the emission (until the marker is queued: the coalesced fence and the flush of commands), the fences queued ahead
        // of the marker, what is left up to the marker's operation (the part that exists only because the marker closes a
        // new batch at the end of the queue), and the front's wake. Per second, in ms/s: divide by the frame rate for ms per
        // frame. Interference: three stamps per forced wait, one per fence finished.
        const ForcedWaitSlice::TailTotals::Taken naf = shared.forced_wait_tail.Take();
        const auto naf_mean_us = [&](u64 ticks) {
            return naf.waits != 0 ? static_cast<double>(ticks) / ticks_per_us / static_cast<double>(naf.waits) : 0.0;
        };
        STATS_LINE(Split, Medium, false,
                   "Forced fence wait tail (NAF-M): {:.0f} waits/s (marker fence real {:.0f}/s, stub {:.0f}/s; nothing "
                   "ahead of it {:.0f}% of the waits); per wait: total {:.0f} us = emission {:.0f} + fences ahead {:.0f} + "
                   "tail after them {:.0f} (p95 {} us) + wake {:.0f}; per second: total {:.2f} ms/s, emission {:.2f}, "
                   "ahead {:.2f}, tail {:.2f}, wake {:.2f} ms/s",
                   per_s(naf.waits), per_s(naf.waits - naf.stubs), per_s(naf.stubs),
                   naf.waits != 0 ? 100.0 * static_cast<double>(naf.queue_empty) / static_cast<double>(naf.waits) : 0.0,
                   naf_mean_us(naf.total), naf_mean_us(naf.emission), naf_mean_us(naf.ahead), naf_mean_us(naf.tail),
                   ForcedWaitSlice::PercentileUs(naf.tail_buckets, 95), naf_mean_us(naf.rest), ms_per_s(naf.total),
                   ms_per_s(naf.emission), ms_per_s(naf.ahead), ms_per_s(naf.tail), ms_per_s(naf.rest));
    }
    {
        // docs/draw-path-plan.md 27 (C-3 relaxed): taken every window, printed at every level while the split runs with
        // acquire_answer other than drain; verify's disagreements must stay zero for noted to be trusted.
        namespace AA = Tegra::Engines::AcquireAnswer;
        const AA::Totals totals = AA::Take(shared.acquire_answer);
        if (const auto answer_mode = static_cast<AA::Mode>(shared.acquire_answer.mode.load(std::memory_order_relaxed));
            answer_mode != AA::Mode::Drain) {
            STATS_LINE(Split, Basic, false, "{}", AA::Format(totals, seconds, answer_mode));
        }
    }
    // docs/gpu-produced-data-plan.md 15.13 step 8 (with 15.9 and 15.17): basic, the first numbers of the acceptance; 3.38:
    // only with the policy gpu_written_lists (cut or indirect), which is what moves its counters (always in the drain).
    if (!emit || Core::Policy::Session().gpu_written_lists_cut) {
        auto& lists = shared.gpu_lists;
        const u64 snapshots_first = Take(lists.snapshots_first);
        const u64 snapshots_epoch = Take(lists.snapshots_epoch);
        const u64 snapshots_outside = Take(lists.snapshots_outside);
        const u64 snapshots_cpu = Take(lists.snapshots_cpu);
        // LW-2 (32.42, LW2-D5): the stale fallbacks by the kind of the mutation that made them stale.
        std::array<u64, 7> stale{};
        u64 stale_total = 0;
        for (size_t kind = 0; kind < stale.size(); ++kind) {
            stale[kind] = Take(lists.copy_fallbacks_stale[kind]);
            stale_total += stale[kind];
        }
        // 15.65: the decider's gauges, doubles stored as their bits (the ticks converted like every counter here).
        const auto gauge = [](const std::atomic<u64>& bits) {
            return std::bit_cast<double>(bits.load(std::memory_order_relaxed));
        };
        STATS_LINE(Split, Basic, false,
                   "GPU-written command lists (15.13): positive entries {:.0f}/s (not composed, an error {:.0f}/s; without a "
                   "copy, resumed {:.0f}/s; "
                   "remapped since the submission {:.0f}/s, counted with EDEN_LIST_DIAG=cmd), front time on them "
                   "{:.0f} us/s (applying held CPU writes first, 15.42: {:.0f} us/s), GPU bytes composed {:.0f}/s; cut points {:.0f}/s, cut waits {:.0f}/s {:.0f} us/s; "
                   "list pages known {}; entries with no GPU-written page and a page a written binding reaches past its "
                   "mark {:.0f}/s (not consumed, 15.25; entries with a GPU-written page are not counted); CPU writes "
                   "over GPU words on known "
                   "list pages {:.0f}/s (writes before a page became a list page are not counted); "
                   "cost path (15.48, 15.51): positive entries starting inside a method's data {:.0f}/s (3D macro "
                   "{:.0f}/s, compute inline {:.0f}/s; resumed entries not classified); of all positive entries, "
                   "those whose download found GPU-modified bytes {:.0f}/s ({:.0f} B/s), those whose drain found the "
                   "back with work {:.0f}/s, drain time {:.0f} us/s (part of the front time above); GPU writes over "
                   "known list pages {:.0f}/s (buffer cache producers only); one read per cut (15.59, gpu_list_reads): "
                   "entries composed from the snapshot {:.0f}/s, snapshots taken {:.0f}/s (first {:.0f}/s, new cut "
                   "{:.0f}/s, page outside {:.0f}/s, CPU writes over GPU words {:.0f}/s), bytes copied into snapshots "
                   "{:.0f} B/s, snapshot reads outside its ranges (an error) {:.0f}/s; verify: entries compared "
                   "{:.0f}/s, with different bytes {:.0f}/s; auto (15.65): n_hat {:.1f} entries per cut, S {:.2f} us, "
                   "E {:.2f} us, C {:.2f} us, b {:.1f}; cuts bought at the first entry {:.0f}/s, bought mid-cut "
                   "{:.0f}/s, rented only {:.0f}/s, refreshes {:.0f}/s, retakes {:.0f}/s; producer copies (LW-2, "
                   "draw-path-plan 32.42): producers that copied {:.0f}/s ({:.0f} pages/s), skipped inside a posted packet "
                   "or a draw scope (must be 0) {:.0f}/s, snapshot pages read from a "
                   "copy {:.0f}/s (after CPU writes {:.0f}/s), downloaded instead: no copy {:.0f}/s, copy short of the GPU words {:.0f}/s, changed "
                   "since the producer {:.0f}/s (draw {:.0f}/s, inline {:.0f}/s, clear {:.0f}/s, upload {:.0f}/s, CPU "
                   "{:.0f}/s, delete {:.0f}/s), tick not submitted (an error) {:.0f}/s; waits for copy ticks with the "
                   "cache's lock held {:.0f} us/s; handle table copies (HT1, critical-path-study 10.144, read only by "
                   "handle_table_read=verify): pages registered {}, refused at the limit {:.0f}/s, pages noted by writes {:.0f}/s, copies {:.0f}/s ({:.0f} B/s), "
                   "producer pages left without a copy {:.0f}/s; the tables of lent draws found: current {:.0f}/s, "
                   "covered in part {:.0f}/s, not registered {:.0f}/s, registered with no copy {:.0f}/s, changed since "
                   "the copy {:.0f}/s",
                   per_s(Take(lists.positive)), per_s(Take(lists.unavailable)), per_s(Take(lists.resumed)),
                   per_s(Take(lists.remapped)),
                   us_per_s(Take(lists.read_ticks)), us_per_s(Take(lists.apply_ticks)), per_s(Take(lists.gpu_bytes)), per_s(Take(lists.cut_points)),
                   per_s(Take(lists.cut_waits)), us_per_s(Take(lists.cut_ticks)),
                   lists.known_pages.load(std::memory_order_relaxed), per_s(Take(lists.reach_entries)),
                   per_s(Take(lists.cpu_reuse)), per_s(Take(lists.in_method)), per_s(Take(lists.in_macro)),
                   per_s(Take(lists.in_inline)), per_s(Take(lists.downloaded)), per_s(Take(lists.downloaded_bytes)),
                   per_s(Take(lists.drain_pending)), us_per_s(Take(lists.drain_ticks)),
                   per_s(Take(lists.list_page_writes)), per_s(Take(lists.snapshot_entries)),
                   per_s(snapshots_first + snapshots_epoch + snapshots_outside + snapshots_cpu),
                   per_s(snapshots_first), per_s(snapshots_epoch), per_s(snapshots_outside), per_s(snapshots_cpu),
                   per_s(Take(lists.snapshot_bytes)), per_s(Take(lists.snapshot_missed)),
                   per_s(Take(lists.verify_compared)), per_s(Take(lists.verify_different)),
                   gauge(lists.auto_entries_per_epoch), gauge(lists.auto_snapshot_ticks) / ticks_per_us,
                   gauge(lists.auto_entry_ticks) / ticks_per_us, gauge(lists.auto_compose_ticks) / ticks_per_us,
                   gauge(lists.auto_break_even), per_s(Take(lists.auto_bought_first)),
                   per_s(Take(lists.auto_bought_mid)), per_s(Take(lists.auto_rented_only)),
                   per_s(Take(lists.auto_refreshes)), per_s(Take(lists.auto_retakes)), per_s(Take(lists.copy_flushes)),
                   per_s(Take(lists.copy_pages)), per_s(Take(lists.copy_skipped_unordered)), per_s(Take(lists.copy_hits)),
                   per_s(Take(lists.copy_hits_after_cpu)), per_s(Take(lists.copy_fallbacks_new)),
                   per_s(Take(lists.copy_fallbacks_incomplete)), per_s(stale_total), per_s(stale[1]), per_s(stale[2]),
                   per_s(stale[3]), per_s(stale[4]), per_s(stale[5]), per_s(stale[6]),
                   per_s(Take(lists.copy_fallbacks_tick)), us_per_s(Take(lists.copy_wait_ticks)),
                   lists.ht_pages.load(std::memory_order_relaxed), per_s(Take(lists.ht_refused)), per_s(Take(lists.ht_noted)),
                   per_s(Take(lists.ht_copies)), per_s(Take(lists.ht_copy_bytes)), per_s(Take(lists.ht_producer_no_copy)),
                   per_s(Take(lists.ht_checks[0])), per_s(Take(lists.ht_checks[1])), per_s(Take(lists.ht_checks[2])),
                   per_s(Take(lists.ht_checks[3])), per_s(Take(lists.ht_checks[4])));
        STATS_LINE(Split, Full, false,
                   "GPU-written command lists, registry (15.9, 15.15): ranges marked in the bits {:.0f}/s (spared by "
                   "the memo {:.0f}/s), bitmap words read {:.0f}/s; provenance adds {:.0f}/s (spared {:.0f}/s), {} "
                   "intervals; reach, only observed (15.25 item 3): ranges marked {:.0f}/s (spared by the memo "
                   "{:.0f}/s), bitmap words read {:.0f}/s; applied CPU writes over list pages (15.36) {:.0f}/s, "
                   "with GPU words retired {:.0f}/s, {:.0f} us/s",
                   per_s(Take(lists.bit_marks)), per_s(Take(lists.bit_marks_saved)), per_s(Take(lists.bit_words)),
                   per_s(Take(lists.word_adds)), per_s(Take(lists.word_adds_saved)),
                   lists.word_intervals.load(std::memory_order_relaxed), per_s(Take(lists.reach_marks)),
                   per_s(Take(lists.reach_marks_saved)), per_s(Take(lists.reach_words)),
                   per_s(Take(lists.retire_searches)), per_s(Take(lists.retire_removed)),
                   us_per_s(Take(lists.retire_ticks)));
    }
    {
        // docs/critical-path-study.md 8.6, SL-5: medium, as the other SL lines; all zero unless gpu_written_lists=indirect.
        auto& indirect = shared.list_indirect;
        const auto named = [&](auto& counters, const auto& names) {
            std::string text;
            u64 total = 0;
            for (size_t i = 0; i < counters.size(); ++i) {
                const u64 value = Take(counters[i]);
                total += value;
                text += fmt::format("{}{} {:.0f}/s", i == 0 ? "" : ", ", names[i], per_s(value));
            }
            return std::pair{total, text};
        };
        static_assert(std::tuple_size_v<decltype(indirect.carried)> == ListIndirect::kind_names.size());
        static_assert(std::tuple_size_v<decltype(indirect.fell_back)> == ListIndirect::fall_back_names.size());
        static_assert(std::tuple_size_v<decltype(indirect.read_back)> == ListIndirect::read_back_names.size());
        static_assert(std::tuple_size_v<decltype(indirect.draw_read_back)> ==
                      ListIndirect::draw_read_back_names.size());
        if (!full_form(BackStatsSelection::Group::Split, BackStatsSelection::Level::Medium)) {
            // 3.38: counted only while the line prints (nothing to take otherwise); the texts are not made.
        } else {
        const auto [candidates, candidates_text] = named(indirect.candidates, ListIndirect::kind_names);
        const auto [carried, carried_text] = named(indirect.carried, ListIndirect::kind_names);
        const auto [fell_back, fell_back_text] = named(indirect.fell_back, ListIndirect::fall_back_names);
        const auto [read_back, read_back_text] = named(indirect.read_back, ListIndirect::read_back_names);
        const auto [draw_read_back, draw_read_back_text] =
            named(indirect.draw_read_back, ListIndirect::draw_read_back_names);
        STATS_LINE(Split, Medium, false,
                   "Indirect lists (SL-5): {}; GPU-written entries of a kind {:.0f}/s ({}); carried {:.0f}/s ({}), "
                   "without the cut wait {:.0f}/s, words placed {:.0f}/s; fell back to cut {:.0f}/s ({}); read back "
                   "after all {:.0f}/s ({}), slots read {:.0f}/s, {:.0f} us/s; back: snapshots {:.0f}/s (read from "
                   "guest memory instead {:.0f}/s), indirect dispatches {:.0f}/s, indirect draws {:.0f}/s (lent to "
                   "the render thread {:.0f}/s), draws that read their words back {:.0f}/s ({}), uploaded words "
                   "landed from the slot {:.0f}/s (read back and written instead {:.0f}/s); verify: carried entries "
                   "compared {:.0f}/s, different from cut {:.0f}/s",
                   Core::Policy::Session().gpu_written_lists_indirect ? "gpu_written_lists=indirect"
                                                                      : "off (nothing carried)",
                   per_s(candidates), candidates_text, per_s(carried), carried_text,
                   per_s(Take(indirect.cut_waits_skipped)), per_s(Take(indirect.words_placed)), per_s(fell_back),
                   fell_back_text, per_s(read_back), read_back_text, per_s(Take(indirect.slots_read)),
                   us_per_s(Take(indirect.read_ticks)), per_s(Take(indirect.snapshots)),
                   per_s(Take(indirect.snapshots_read)), per_s(Take(indirect.indirect_dispatches)),
                   per_s(Take(indirect.indirect_draws)), per_s(Take(indirect.indirect_draws_lent)),
                   per_s(draw_read_back), draw_read_back_text, per_s(Take(indirect.owed_landed)), per_s(Take(indirect.owed_written)),
                   per_s(Take(indirect.verify_compared)), per_s(Take(indirect.verify_different)));
        }
    }
    {
        FenceWaitStats::Totals fence_waits{};
        fence_waits.quiet = Take(shared.fence_wait_quiet);
        fence_waits.pending = Take(shared.fence_wait_pending);
        fence_waits.unknown = Take(shared.fence_wait_unknown);
        for (size_t reason = 0; reason < fence_waits.reasons.size(); ++reason) {
            fence_waits.reasons[reason] = Take(shared.fence_wait_reasons[reason]);
        }
        fence_waits.coalesced = Take(shared.fence_wait_coalesced);
        fence_waits.quiet_bytes = Take(shared.fence_wait_quiet_bytes);
        fence_waits.pending_bytes = Take(shared.fence_wait_pending_bytes);
        fence_waits.quiet_image_bytes = Take(shared.fence_wait_quiet_image_bytes);
        fence_waits.pending_image_bytes = Take(shared.fence_wait_pending_image_bytes);
        fence_waits.quiet_batches = Take(shared.fence_wait_quiet_batches);
        fence_waits.pending_batches = Take(shared.fence_wait_pending_batches);
        fence_waits.pending_wait_us = static_cast<double>(Take(shared.fence_wait_pending_ticks)) / ticks_per_us;
        fence_waits.quiet_wait_us = static_cast<double>(Take(shared.fence_wait_quiet_ticks)) / ticks_per_us;
        fence_waits.quiet_skipped = Take(shared.fence_wait_quiet_skipped);
        STATS_LINE(Split, Medium, FenceWaitStats::Alarm(fence_waits), "{}", FenceWaitStats::Report(fence_waits, seconds));
        // B4 step 8 (docs/native-shader-gaps.md S15.44): task and mesh pipelines and draws; zeros on a game without them.
        // 3.38: the refusals (the alarm) are counted at every level; the rest while the line prints.
        if (full_form(BackStatsSelection::Group::Mesh, BackStatsSelection::Level::Medium)) {
            STATS_LINE(Mesh, Medium, false, "{}", MeshStats::Report(MeshStats::Get(), seconds));
        } else {
            u64 refusals = 0;
            for (size_t i = 1; i < MeshStats::Get().pipeline_refusals.size(); ++i) {
                refusals += Take(MeshStats::Get().pipeline_refusals[i]);
            }
            for (size_t i = 1; i < MeshStats::Get().draw_refusals.size(); ++i) {
                refusals += Take(MeshStats::Get().draw_refusals[i]);
            }
            STATS_ALARM_ONLY(refusals != 0, "[Mesh] pipelines: {} task or mesh pipelines or draws refused (alarm; {})",
                             refusals, NOT_MEASURED);
        }
    }
    // The split front's waits for the back (full drains) and for ring space: basic counters, printed on the basic line
    // below (docs/back-thread-split-plan.md 3.38/3.39; before, on the medium "Cache locks" line).
    const u64 drains = Take(shared.drains);
    const u64 drain_ticks = Take(shared.drain_ticks);
    const u64 space_ticks = Take(shared.space_ticks);
    const u64 front_slept = Take(shared.front_slept);
    const u64 front_wake = Take(shared.front_wake);
    const u64 front_wake_count = Take(shared.front_wake_count);
    const u64 drain_to_publish = Take(shared.drain_to_publish);
    const u64 drain_to_publish_count = Take(shared.drain_to_publish_count);
    const u64 front_guest_waits = Take(shared.front_guest_waits);
    const u64 front_guest_wait = Take(shared.front_guest_wait);
    const u64 front_pending_sleep = Take(shared.front_pending_sleep);
    // front_publish (ring_publish.h): taken every window.
    const u64 publishes_batch = Take(shared.ring_publish.batch);
    const u64 publishes_idle = Take(shared.ring_publish.back_idle);
    const u64 publishes_explicit = Take(shared.ring_publish.explicit_publishes);
    const u64 publish_words = Take(shared.ring_publish.words);
    // The front's wall time minus its waits (drains, ring space, guest submissions, suspended
    // channels): parsing command lists, running macros and sending to the back.
    const u64 front_waits = drain_ticks + space_ticks + front_guest_wait + front_pending_sleep;
    const std::string front_busy =
        d.back_loop ? fmt::format("{:.1f}%", static_cast<double>(front_waits) < wall_ticks
                                                 ? 100.0 - pct(front_waits)
                                                 : 0.0)
                    : std::string{"n/a"};
    const auto avg_us = [ticks_per_us](u64 ticks, u64 count) {
        return count != 0 ? static_cast<double>(ticks) / ticks_per_us / static_cast<double>(count)
                          : 0.0;
    };
    STATS_LINE(Perf, Basic, false,
             "Split handoffs: front slept {:.2f} times per drain, woke {:.1f} us after the back's call; "
             "drain end to next publish {:.1f} us; back idle {:.0f} times/s ({:.1f} us each), slept "
             "{:.0f}% of them ({:.1f} ms/s asleep), woke {:.1f} us after the front's call; front waiting for guest "
             "submissions {:.0f} times/s, {:.0f} us/s, sleeping on suspended channels {:.0f} us/s; "
             "front otherwise busy {}; publishes {:.0f}/s ({:.1f} words each): batch {:.0f}/s, back idle {:.0f}/s, "
             "explicit {:.0f}/s. Split front: {:.0f} drains/s waiting {:.0f} us/s, ring space {:.0f} us/s",
             drains != 0 ? static_cast<double>(front_slept) / static_cast<double>(drains) : 0.0,
             avg_us(front_wake, front_wake_count), avg_us(drain_to_publish, drain_to_publish_count),
             per_s(d.back_idle_episodes), avg_us(d.back_idle, d.back_idle_episodes),
             d.back_idle_episodes != 0 ? static_cast<double>(d.back_slept) * 100.0 /
                                             static_cast<double>(d.back_idle_episodes)
                                       : 0.0,
             us_per_s(d.back_sleep_ticks) / 1000.0,
             avg_us(d.back_wake, d.back_wake_count), per_s(front_guest_waits),
             us_per_s(front_guest_wait), us_per_s(front_pending_sleep), front_busy,
             per_s(publishes_batch + publishes_idle + publishes_explicit),
             publishes_batch + publishes_idle + publishes_explicit != 0
                 ? static_cast<double>(publish_words) /
                       static_cast<double>(publishes_batch + publishes_idle + publishes_explicit)
                 : 0.0,
             per_s(publishes_batch), per_s(publishes_idle), per_s(publishes_explicit), per_s(drains),
             us_per_s(drain_ticks), us_per_s(space_ticks));
    const auto invalidation_text = [&](const char* name, InvalidationCounters& counters) {
        const u64 batches = Take(counters.batches);
        const u64 ranges = Take(counters.ranges);
        const u64 merged = Take(counters.merged);
        const u64 pages = Take(counters.pages);
        return fmt::format("{} {:.0f} batches/s, {:.1f} ranges each, {:.1f} after joining touching "
                           "ones, {:.1f} distinct pages",
                           name, per_s(batches), avg(ranges, batches), avg(merged, batches),
                           avg(pages, batches));
    };
    STATS_LINE(Held, Full, false, "Invalidation batches: {}; {}", invalidation_text("held guest writes", shared.held_writes),
               invalidation_text("flush caching", shared.flush_caching));
    // V10.3 item 4 (docs/speed-round.md): the flush caching batches above by origin and by what they changed.
    STATS_LINE(Held, Full, false, "{}", DrawPathStats::FormatFlush(DrawPathStats::TakeFlush(shared.flush_batches), seconds));
    // docs/draw-path-plan.md 18.2: the cuts of the draw path (policy draw_shortcuts) and the differences their self-check found.
    STATS_LINE(Descriptors, Full, false, "{}", DrawShortcuts::Format(DrawShortcuts::Take(shared.draw_shortcuts), seconds));
    // docs/draw-path-plan.md 18.2 item 5 (ID-0): the batches above that would have changed nothing in any cache.
    STATS_LINE(Held, Full, false, "{}", DrawShortcuts::FormatQuiet(TakeQuietTotals(), seconds));
    // docs/draw-path-plan.md 32.30 item 2 (BC-G1): the geometry memos.
    {
        const GeometryBindingMemo::Totals memo = GeometryBindingMemo::Take(shared.geometry_bind_memo);
        STATS_LINE(Perf, Basic, false, "{}", GeometryBindingMemo::Format(memo, seconds));
    }
    // Experiment QR-1 (qmd_read=inline, always on): the QMD reads by scope (video_core/qmd_read.h).
    {
        const QmdRead::Totals qmd = QmdRead::Take(shared.qmd_read);
        STATS_LINE(Perf, Basic, false, "{}", QmdRead::Format(qmd, seconds));
    }
    // docs/draw-path-plan.md 23 (RR1): the cuts in the register writes of the back thread.
    STATS_LINE(Held, Full, false, "{}", RingShortcuts::Format(RingShortcuts::Take(shared.ring_shortcuts), seconds));
    const u64 unregistered = Take(shared.cpu_write_unregistered);
    const u64 held = Take(shared.cpu_write_held);
    const u64 written = Take(shared.cpu_write_written);
    STATS_LINE(Held, Full, false,
             "Guest CPU writes to cached pages: buffer cache answered unregistered {:.0f}/s, held "
             "{:.0f}/s, written {:.0f}/s; held on one of the core's last 16 held pages {:.0f}/s",
             per_s(unregistered), per_s(held), per_s(written), per_s(Take(shared.cpu_write_would_hit)));
    {
        // Two different things (docs/t4-coherence-fix-plan.md, 9.4): the PERMISSION is what CanReorderUpload said at its
        // two callers; the EFFECT is the path CopyBuffer took (the upload_cmdbuf only for the stream buffer AND the permission).
        const auto bps = [&](u64 bytes) { return static_cast<double>(bytes) / 1024.0 / seconds; };
        STATS_LINE(Upload, Full, false,
                 "Upload reordering. PERMISSION (CanReorderUpload at MappedUploadMemory/InlineMemoryImplementation): "
                 "can {:.1f}/s ({:.1f} KiB/s), cannot {:.1f}/s ({:.1f} KiB/s). EFFECT (CopyBuffer path): to the "
                 "upload command buffer {:.1f}/s ({:.1f} KiB/s), in order from the stream buffer {:.1f}/s ({:.1f} KiB/s), "
                 "in order from any source other than the stream buffer (uploads from other staging included, not only "
                 "non-upload copies) {:.1f}/s ({:.1f} KiB/s). Begin barriers recorded into the upload command buffer (T4.3 M2, "
                 "counted on the worker) {:.1f}/s",
                 per_s(Take(shared.reorder_can_n)), bps(Take(shared.reorder_can_bytes)),
                 per_s(Take(shared.reorder_cannot_n)), bps(Take(shared.reorder_cannot_bytes)),
                 per_s(Take(shared.copy_upload_cmdbuf_n)), bps(Take(shared.copy_upload_cmdbuf_bytes)),
                 per_s(Take(shared.copy_in_order_upload_n)), bps(Take(shared.copy_in_order_upload_bytes)),
                 per_s(Take(shared.copy_in_order_other_n)), bps(Take(shared.copy_in_order_other_bytes)),
                 per_s(Take(shared.upload_begin_barriers)));
    }
    {
        const u64 dirty_held = Take(shared.dirty_held_calls);
        const u64 dirty_cross = Take(shared.dirty_cross_calls);
        const auto source = [&](BackStats::DirtySource s) {
            return per_s(Take(shared.dirty_cross_by_source[static_cast<size_t>(s)]));
        };
        const u64 inv_total = Take(shared.invalidate_total);
        const u64 inv_empty = Take(shared.invalidate_empty);
        const u64 inv_data = Take(shared.invalidate_data);
        STATS_LINE(Held, Full, false,
                 "Dirty 2 KiB crossings: held pieces {:.0f}/s, crossing 2 KiB "
                 "{:.1f}/s ({:.0f} B/s, {:.2f}% of held); by source: Write<T> {:.1f}/s, WriteBlock "
                 "{:.1f}/s, ZeroBlock {:.1f}/s, cache op {:.1f}/s, exclusive {:.1f}/s, other {:.1f}/s; "
                 "InvalidateGPUCache {:.0f}/s: empty {:.0f}/s, with data {:.0f}/s",
                 per_s(dirty_held), per_s(dirty_cross), per_s(Take(shared.dirty_cross_bytes)),
                 dirty_held != 0 ? static_cast<double>(dirty_cross) * 100.0 / static_cast<double>(dirty_held) : 0.0,
                 source(DirtySource::WriteT), source(DirtySource::WriteBlock),
                 source(DirtySource::ZeroBlock), source(DirtySource::CacheOp),
                 source(DirtySource::Exclusive), source(DirtySource::Other), per_s(inv_total),
                 per_s(inv_empty), per_s(inv_data));
        // The writer cost of the grain (docs/t4-coherence-fix-plan.md, revisions 5 and 6): how many times a writer took the guard
        // of its manager (the swap of the transformation in CollectOne), summed over the managers the System registered. The
        // counters are cumulative and never reset: the reader keeps the previous values and reports the difference. Counted
        // only with the statistics on (this report only exists then).
        static Core::DirtyGuardReader guard_reader;
        const u64 guard_takes = guard_reader.ReadDelta(Core::SessionDirtyGuardRegistry());
        const size_t grain = Core::DirtyGrainBytes(Core::SessionDirtyGrain());
        // The caveat of grain-4 at the end of the line (the same text as the start-up line); nothing for legacy-64. The beginning of the
        // line and the "guard taken ... of the held pieces" part keep their format: the planner's scripts read them.
        const std::string_view note = Core::HeldWriteGrainMitigationNote(Core::SessionDirtyGrain());
        STATS_LINE(Held, Full, false,
                 "held_write_grain {} ({} B, transformation {} B, origin: {}): guard taken (transformation swaps) {:.1f}/s, "
                 "{:.2f}% of the held pieces; Collect-side only, the Gather ranges are in \"Invalidation batches\"{}{}",
                 Core::HeldWriteGrainName(Core::SessionDirtyGrain()), grain, grain * 32,
                 Core::HeldWriteGrainOriginName(Core::SessionHeldWriteGrain().origin),
                 per_s(guard_takes),
                 dirty_held != 0 ? static_cast<double>(guard_takes) * 100.0 / static_cast<double>(dirty_held) : 0.0,
                 note.empty() ? "" : "; ", note);
    }
    {
        // Size and alignment of the held pieces (docs/t4-coherence-fix-plan.md, 4). Compare the loading window with the
        // stable scene by the time of the report. It sizes the writes OUTSIDE the guarantee of O1 and the cost estimate in
        // pieces and grains; it does NOT measure neighbouring bytes with diverging GPU data, nor losses.
        auto& hs = shared.held_shape;
        const u64 pieces = Take(hs.pieces);
        const u64 bytes = Take(hs.bytes);
        const u64 empty = Take(hs.empty);
        const u64 under_4 = Take(hs.under_4);
        const auto pct_of_held = [pieces](u64 value) {
            return pieces != 0 ? static_cast<double>(value) * 100.0 / static_cast<double>(pieces) : 0.0;
        };
        std::array<std::array<u64, static_cast<size_t>(HeldShape::Align::Count)>, HeldShape::kGrains.size()> align{};
        for (size_t g = 0; g < HeldShape::kGrains.size(); ++g) {
            for (size_t c = 0; c < align[g].size(); ++c) {
                align[g][c] = Take(hs.align[g][c]);
            }
        }
        std::array<u64, HeldShape::kCostSlots> cost_pieces{}, cost_grains{};
        for (size_t i = 0; i < HeldShape::kCostSlots; ++i) {
            cost_pieces[i] = Take(hs.cost_pieces[i]);
            cost_grains[i] = Take(hs.cost_grains[i]);
        }
        std::array<u64, static_cast<size_t>(DirtySource::Count)> by_source{}, by_source_bytes{};
        for (size_t s = 0; s < by_source.size(); ++s) {
            by_source[s] = Take(hs.pieces_by_source[s]);
            by_source_bytes[s] = Take(hs.bytes_by_source[s]);
        }
        const auto src_text = [&](DirtySource s) {
            const size_t i = static_cast<size_t>(s);
            return fmt::format("{:.1f}/s {:.0f} B/s", per_s(by_source[i]), per_s(by_source_bytes[i]));
        };
        const auto align_text = [&](size_t g) {
            const auto& a = align[g];
            return fmt::format("both {:.1f}% / address only {:.1f}% / size only {:.1f}% / neither {:.1f}%",
                               pct_of_held(a[static_cast<size_t>(HeldShape::Align::Both)]),
                               pct_of_held(a[static_cast<size_t>(HeldShape::Align::AddressOnly)]),
                               pct_of_held(a[static_cast<size_t>(HeldShape::Align::SizeOnly)]),
                               pct_of_held(a[static_cast<size_t>(HeldShape::Align::Neither)]));
        };
        STATS_LINE(Held, Full, false,
                 "Held pieces by size and alignment (sizes the writes outside the O1 guarantee; does not measure "
                 "diverging neighbour bytes or losses): pieces {:.0f}/s, {:.0f} B/s, zero-size {:.1f}/s; by source: "
                 "Write<T> [{}], WriteBlock [{}], ZeroBlock [{}], cache op [{}], exclusive [{}], other [{}]; "
                 "under 4 B {:.2f}%; 4 B-aligned (address, size): {}; 8 B-aligned: {}; Collect pieces/piece "
                 "(T = 32 x grain) grain 4: {:.3f}, grain 8: {:.3f}, 64 B baseline (2 KiB): {:.3f}; grains "
                 "touched/piece grain 4: {:.2f}, grain 8: {:.2f}, 64 B: {:.2f}",
                 per_s(pieces), per_s(bytes), per_s(empty), src_text(DirtySource::WriteT),
                 src_text(DirtySource::WriteBlock), src_text(DirtySource::ZeroBlock), src_text(DirtySource::CacheOp),
                 src_text(DirtySource::Exclusive), src_text(DirtySource::Other), pct_of_held(under_4), align_text(0),
                 align_text(1), avg(cost_pieces[0], pieces), avg(cost_pieces[1], pieces),
                 avg(cost_pieces[2], pieces), avg(cost_grains[0], pieces), avg(cost_grains[1], pieces),
                 avg(cost_grains[2], pieces));
    }
    // EDEN_LIST_DIAG (parts pop, blk): totals and rate of its counters, empty when it is off.
    for (const std::string& line : ListDiag::ReportLines(seconds)) {
        STATS_LINE(Ungrouped, Basic, false, "{}", line);
    }
    STATS_LINE(Perf, Medium, false,
             "Cache locks: {}; {}; {}; {}", lock_text("OnCPUWrite", shared.cpu_write),
             lock_text("cached writes", shared.cached_writes), lock_text("other", shared.other_locks),
             lock_text("draw thread outside draws", shared.draw_thread_locks));
    // docs/draw-path-plan.md 11.1: per guest core, acquisitions per second and microseconds waiting per second of the
    // OnCPUWrite bucket | the `other` bucket of the line above; the draw thread is in neither.
    STATS_LINE(Held, Full, false, "Lock waits by guest core (11.1; OnCPUWrite | other): {}", core_locks());
    // docs/draw-path-plan.md 11.3 (E2a): what the held-write mirror answered without the lock, and what `verify` found.
    STATS_LINE(Held, Full, false,
               "Held write answers (11.3; held_write_answer=mirror): held by the mirror without the lock {:.0f}/s; verify: "
               "{:.0f} checks/s under the lock, {} disagreements in this window, {} in the process",
               per_s(mirror_hits), per_s(verify_checks), verify_disagree,
               shared.held_verify_disagree_total.load(std::memory_order_relaxed));
    // docs/draw-path-plan.md 19.1: what the guest threads ask through the JIT's callbacks, by guest core. 3.38: counted while
    // the line prints (medium level).
    STATS_LINE(Perf, Medium, false, "{}", GuestCallbacks::Format(GuestCallbacks::Take(shared.guest_callbacks), seconds));
    // docs/critical-path-study.md 10.110: do the guest writes of OnCPUWrite land on the same pages batch after batch? Taken
    // (and so emptied) whenever the probes ran, printed or not, like every line above; the owner takes its buffer cache lock.
    {
        WritePageCensus::Summary census;
        u64 census_batches = 0;
        const WriteCensusSource* const source = write_census_source.load(std::memory_order_acquire);
        if (source != nullptr && source->take != nullptr &&
            Probes(BackStatsSelection::Group::Perf, BackStatsSelection::Level::Medium) &&
            source->take(source->context, census, census_batches)) {
            const u64 all_calls = census.calls + census.overflow_calls;
            STATS_LINE(Perf, Medium, false,
                       "Write page census: {:.0f} OnCPUWrite calls/s on {} distinct pages; {} pages written in >={}% of {} "
                       "batches take {:.1f}% of the calls; {} calls past the table",
                       per_s(all_calls), census.distinct_pages, census.steady_pages, WritePageCensus::SteadyPercent,
                       census_batches,
                       all_calls != 0 ? static_cast<double>(census.calls_on_steady) * 100.0 / static_cast<double>(all_calls)
                                      : 0.0,
                       census.overflow_calls);
        }
    }
    // V4.3 item 4 (docs/speed-round.md): shader builds of the window, after every older line of the report. The builds are
    // measured at every level (the [Shaders] slow lines): taken every window.
    const auto shader_builds = ShaderBuildStats::Take(shared.shader_builds);
    STATS_LINE(Shaders, Medium, false, "{}", ShaderBuildStats::FormatPeriodic(shader_builds));
}
#undef STATS_LINE

void Report(VideoMemoryQuery query, void* context) {
    const auto now_time = std::chrono::steady_clock::now();
    const u64 now_stamp = Stamp();
    if (window_stamp == 0) {
        // Stats-B1: the counters of the previous game are emptied before the window opens, so that numerator and
        // denominator of the first window start at the same instant (as draw_thread already does).
        Report(true, now_time, now_stamp, nullptr, nullptr);
        window_time = now_time;
        window_stamp = now_stamp;
        draw_thread = DrawThread{};
        return;
    }
    if (now_time - window_time < std::chrono::seconds{4}) {
        return;
    }
    Report(false, now_time, now_stamp, query, context);
}

} // namespace VideoCommon::BackStats

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "video_core/shader_build_stats.h"

// docs/draw-path-plan.md 32.160 (BAL-0): the route table. One place declares, for each front drain site and for each
// operation that E runs after catching the render thread (R) up, what the caller reads after the wait or what the
// operation touches, and its ROUTE:
//  - a front drain site: "e-r" (the front waits for E to consume everything sent, then for R to play every packet E
//    posted: today) or "e" (it waits for E only; the rasterizer entries it reaches afterwards catch R up themselves);
//  - an operation: "e" (E catches R up and runs it: today), "lend" (R runs it while E is parked) or "post" (R runs it
//    and E goes on).
// Each row lists the routes the design names and the ones IMPLEMENTED. A route the table lists but does not implement is
// refused at startup (core/policy_registry.h Resolve: an error on the [Policy] line, the entry keeps today's route). A row
// gets a policy, `route_<name>`, only when it lists more than one route (kMovable): a policy whose only other choice is a
// refusal would be noise in the effective line.
//
// Only with render_thread=on: with another mode there is no posted work, every route is today's, and the rasterizer says
// so in the log (the policies are read but inactive).
//
// Pure (standard library and shader_build_stats.h's number format only): the tests run THE table, THE selection and THE
// line (src/tests/video_core/render_route.cpp, built by tools/policy-harness).
namespace VideoCommon::RenderRoute {

enum class Route : std::uint8_t {
    EThenR, ///< drain: E, then R (today); the policy's name is "e-r" (the plan's "e+r": '+' is not a mode character)
    E,      ///< drain: E only; operation: R caught up, run on E (today)
    Lend,   ///< operation: R runs it, E parked
    Post,   ///< operation: R runs it, E goes on
    Count,
};

[[nodiscard]] constexpr std::string_view RouteName(Route route) {
    switch (route) {
    case Route::EThenR:
        return "e-r";
    case Route::E:
        return "e";
    case Route::Lend:
        return "lend";
    case Route::Post:
        return "post";
    case Route::Count:
        break;
    }
    return "?";
}

/// A set of routes, one bit per Route.
using RouteSet = std::uint8_t;
[[nodiscard]] constexpr RouteSet Set(Route route) {
    return static_cast<RouteSet>(1U << static_cast<unsigned>(route));
}
[[nodiscard]] constexpr bool Has(RouteSet set, Route route) {
    return (set & Set(route)) != 0;
}

enum class Kind : std::uint8_t { Drain, Operation, Draw };

/// The rows. The drain sites follow BackStats::DrainSite (back_thread_stats.h; asserted in gpu_split.cpp), the operations
/// RenderView::CatchUpSite (render_view.h; asserted in vk_rasterizer.cpp).
enum class Entry : std::uint8_t {
    DrainOther,
    DrainBind,
    DrainNativeAcquire,
    DrainSemaphoreAcquire,
    DrainAcquire,
    DrainMacroMemory,
    DrainFront3D,
    DrainFrontCompute,
    DrainSignalSync,
    DrainListCut,
    DrainGpuWrittenList,
    DrainBackMacroRead,
    DrainBackMacroReplay,
    DrainBackMacroCode,
    DrainBackMacroEscape,
    DrainBackMacroVerify,
    OpClear,
    OpWaitForIdle,
    OpQuery,
    OpSignalFence,
    OpReleaseFences,
    OpDispatchCompute,
    OpBlitCopy,
    OpMemoryInvalidate,
    OpMemoryFlush,
    OpSubmit,
    OpBindChannel,
    OpLendDraw,
    OpDescriptorRoom,
    OpStorageScatter,
    OpOther,
    CarriedDraw,
    Count,
};

inline constexpr std::size_t EntryCount = static_cast<std::size_t>(Entry::Count);
inline constexpr std::size_t DrainSiteCount = static_cast<std::size_t>(Entry::DrainBackMacroVerify) + 1;
inline constexpr std::size_t FirstOperation = static_cast<std::size_t>(Entry::OpClear);
inline constexpr std::size_t OperationCount = static_cast<std::size_t>(Entry::OpOther) + 1 - FirstOperation;

struct Row {
    Entry entry;
    Kind kind;
    std::string_view name;    ///< the policy is "route_" + name
    Route today;              ///< the route before this table (the default)
    RouteSet listed;          ///< the routes the design names for the row
    RouteSet implemented;     ///< the routes the code runs (today's always)
    std::string_view touches; ///< drain: what the caller reads after the wait; operation: what it reads and writes
    std::string_view why;     ///< why a listed route is not implemented, or what makes an implemented one sound
};

inline constexpr RouteSet DrainBoth = Set(Route::EThenR) | Set(Route::E);
inline constexpr RouteSet DrainToday = Set(Route::EThenR);
inline constexpr RouteSet OpListed = Set(Route::E) | Set(Route::Lend) | Set(Route::Post);
inline constexpr RouteSet OpToday = Set(Route::E);

// The operations' lend and post routes: 32.160 part 1 (the reference lends them in its fast mode, which only moves where
// the CPU time shows; posting the dispatch and the inline upload, C2-5, was refused without the compute state's snapshot
// and the buffer cache's order between E and R). Listed so that a run can name them; none has a policy yet.
inline constexpr std::string_view OpWhy =
    "lend and post not implemented: 32.160 part 1 (lending only moves the CPU time; posting needs the operation's state "
    "snapshot and the buffer cache's order between E and R, C2-5)";

// BAL-1: why route e is sound for a drain row that implements it. What the front reads or writes after it is E's (E runs
// ahead of R with the same reads and writes), or goes through a rasterizer entry that catches R up first (CatchUpRender's
// front branch; MustFlushRegion only for its texture part). A posted operation writes no guest word while R plays it: a
// samples report goes to the fence manager's uncommitted operations (query_cache.h CounterReportAt: SyncOperation or
// SignalFenceCoalescedDeferred), which only a fence entry runs, and those catch R up; with release_landing=fenced its own
// fence lands on the fence thread, as late as the GPU makes it. So the reference's mark of the last guest-writing
// operation (xFritchx gpu_split.cpp GuestWriteOpMark) has nothing to cover here.
inline constexpr std::string_view ERead =
    "e: the caller reads E's state or guest memory no posted operation writes while R plays it; what it reaches of R "
    "goes through a rasterizer entry that catches R up first";

inline constexpr std::array<Row, EntryCount> kTable{{
    {Entry::DrainOther, Kind::Drain, "drain_other", Route::EThenR, DrainToday, DrainToday,
     "unknown: a caller that names no site", "e not listed: an unknown caller cannot be audited"},
    {Entry::DrainBind, Kind::Drain, "drain_bind", Route::EThenR, DrainToday, DrainToday,
     "nothing; it then writes the memory manager's native tiling flag and the shared native macro context's "
     "native_turing (Puller::ProcessBindMethod)",
     "e not listed: R reads both while it plays (the texture cache's tiling through the memory manager, the view "
     "engine's macro context); only E's state may be written with R running"},
    {Entry::DrainNativeAcquire, Kind::Drain, "drain_native_acquire", Route::EThenR, DrainBoth, DrainBoth,
     "the semaphore word (ReadNativeSemaphoreWord: MustFlushRegion for the buffer cache, FlushRegion when it must, then "
     "guest memory), PendingFenceWork, ReleaseFences; E's release notes",
     ERead},
    {Entry::DrainSemaphoreAcquire, Kind::Drain, "drain_semaphore_acquire", Route::EThenR, DrainBoth, DrainBoth,
     "the semaphore word (guest memory; ReadNativeSemaphoreWord on a native channel), ReleaseFences; E's release notes",
     ERead},
    {Entry::DrainAcquire, Kind::Drain, "drain_acquire", Route::EThenR, DrainBoth, DrainBoth,
     "the semaphore word (guest memory), ReleaseFences", ERead},
    {Entry::DrainMacroMemory, Kind::Drain, "drain_macro_memory", Route::EThenR, DrainBoth, DrainBoth,
     "guest memory through the memory manager's ReadBlock (FlushRegion of every cache), the GPU-written page bits, the "
     "posted marks (atomics)",
     ERead},
    {Entry::DrainFront3D, Kind::Drain, "drain_front_3d", Route::EThenR, DrainToday, DrainToday,
     "the 3D engine's registers, shadow and method sink (ConsumeSink runs the held writes)",
     "e not listed: once per front state; the sink's writes are not audited against R"},
    {Entry::DrainFrontCompute, Kind::Drain, "drain_front_compute", Route::EThenR, DrainToday, DrainToday,
     "the compute engine's registers (the front takes its macros)",
     "e not listed: once per front state, nothing to gain"},
    {Entry::DrainSignalSync, Kind::Drain, "drain_signal_sync", Route::EThenR, DrainBoth, DrainBoth,
     "nothing; then SignalFence", ERead},
    {Entry::DrainListCut, Kind::Drain, "drain_list_cut", Route::EThenR, DrainBoth, DrainBoth,
     "the command list entry: the words as submitted, guest memory through ReadBlock, or the GPU-written list reads",
     ERead},
    {Entry::DrainGpuWrittenList, Kind::Drain, "drain_gpu_written_list", Route::EThenR, DrainBoth, DrainBoth,
     "ReadGpuWrittenList, TakeGpuWrittenListSnapshot, ReadListSlots (all catch R up first), the page table", ERead},
    {Entry::DrainBackMacroRead, Kind::Drain, "drain_back_macro_read", Route::EThenR, DrainBoth, DrainBoth,
     "a 3D register a back-run macro may have written (E's engine)", ERead},
    {Entry::DrainBackMacroReplay, Kind::Drain, "drain_back_macro_replay", Route::EThenR, DrainBoth, DrainBoth,
     "a shadow word a back-run macro may have written (E's engine)", ERead},
    {Entry::DrainBackMacroCode, Kind::Drain, "drain_back_macro_code", Route::EThenR, DrainBoth, DrainBoth,
     "nothing of R: the old macro code's calls are run by E", ERead},
    {Entry::DrainBackMacroEscape, Kind::Drain, "drain_back_macro_escape", Route::EThenR, DrainBoth, DrainBoth,
     "E's 3D registers and shadow, copied to the front", ERead},
    {Entry::DrainBackMacroVerify, Kind::Drain, "drain_back_macro_verify", Route::EThenR, DrainToday, DrainToday,
     "E's 3D registers around a checked call (macro_on_back=verify)", "e not listed: a diagnostic mode"},
    {Entry::OpClear, Kind::Operation, "op_clear", Route::E, OpListed, OpToday,
     "the texture cache and the scheduler (posted as a packet when the samples budget allows: TryPostClear)", OpWhy},
    {Entry::OpWaitForIdle, Kind::Operation, "op_wait_for_idle", Route::E, OpListed, OpToday,
     "the query cache, the buffer runtime and the scheduler (posted when it can: the WFI packet)", OpWhy},
    {Entry::OpQuery, Kind::Operation, "op_query", Route::E, OpListed, OpToday,
     "the query cache and the samples counter (samples reports carried when the budget allows: TryPostQuery)", OpWhy},
    {Entry::OpSignalFence, Kind::Operation, "op_signal_fence", Route::E, OpListed, OpToday,
     "the fence manager, the caches' async downloads, the scheduler", OpWhy},
    {Entry::OpReleaseFences, Kind::Operation, "op_release_fences", Route::E, OpListed, OpToday,
     "the fence manager and the guest memory its operations write", OpWhy},
    {Entry::OpDispatchCompute, Kind::Operation, "op_dispatch_compute", Route::E, OpListed, OpToday,
     "the compute engine, both caches, the scheduler (also the SL-5 slot snapshots)", OpWhy},
    {Entry::OpBlitCopy, Kind::Operation, "op_blit_copy", Route::E, OpListed, OpToday,
     "the texture and buffer caches, the scheduler", OpWhy},
    {Entry::OpMemoryInvalidate, Kind::Operation, "op_memory_invalidate", Route::E, OpListed, OpToday,
     "every cache's page tracking", OpWhy},
    {Entry::OpMemoryFlush, Kind::Operation, "op_memory_flush", Route::E, OpListed, OpToday,
     "every cache's downloads, the scheduler (Finish)", OpWhy},
    {Entry::OpSubmit, Kind::Operation, "op_submit", Route::E, OpListed, OpToday, "the scheduler", OpWhy},
    {Entry::OpBindChannel, Kind::Operation, "op_bind_channel", Route::E, OpListed, OpToday,
     "the caches' channel state and R's view engine", OpWhy},
    {Entry::OpLendDraw, Kind::Operation, "op_lend_draw", Route::E, OpListed, OpToday,
     "a draw E lends (the catch-up before the lend)", OpWhy},
    {Entry::OpDescriptorRoom, Kind::Operation, "op_descriptor_room", Route::E, OpListed, OpToday,
     "the descriptor queue's slice", OpWhy},
    {Entry::OpStorageScatter, Kind::Operation, "op_storage_scatter", Route::E, OpListed, OpToday,
     "the buffer runtime's storage writes, the scheduler", OpWhy},
    {Entry::OpOther, Kind::Operation, "op_other", Route::E, OpListed, OpToday,
     "pipeline removals, barriers, captures, presentation, the cap", OpWhy},
    {Entry::CarriedDraw, Kind::Draw, "carried_draw", Route::Lend, Set(Route::Lend) | Set(Route::Post),
     Set(Route::Lend) | Set(Route::Post),
     "SL-5's draw from a list slot (DrawCarried): the slot's draw command, the buffer side, the scheduler",
     "post: posted as a plain draw (TryPostDraw: E's buffer side, R's texture side and recording), R records the "
     "vkCmdDrawIndirect from the slot's buffer and offset taken by value; the slot's snapshot stays E's (it catches R up "
     "and records the copy before the draw is posted, outside the render pass), so a later snapshot of the same slot is "
     "recorded after R recorded this draw; the read-backs stay before the post; whatever TryPostDraw refuses is lent, "
     "counted by reason"},
}};

[[nodiscard]] constexpr const Row& RowOf(Entry entry) {
    return kTable[static_cast<std::size_t>(entry)];
}

/// The rows with a policy, in the order of their entries in the policy registry (core/policy_registry.h kEntries, after
/// front_release_notes; checked by the tests): the rows that list more than one route.
inline constexpr std::array<Entry, 12> kMovable{{
    Entry::DrainNativeAcquire,
    Entry::DrainSemaphoreAcquire,
    Entry::DrainAcquire,
    Entry::DrainMacroMemory,
    Entry::DrainSignalSync,
    Entry::DrainListCut,
    Entry::DrainGpuWrittenList,
    Entry::DrainBackMacroRead,
    Entry::DrainBackMacroReplay,
    Entry::DrainBackMacroCode,
    Entry::DrainBackMacroEscape,
    Entry::CarriedDraw,
}};

/// The routes a movable row's policy offers, in mode order: today's first, then the other listed ones by Route order.
[[nodiscard]] constexpr std::array<Route, 2> PolicyRoutes(Entry entry) {
    const Row& row = RowOf(entry);
    std::array<Route, 2> routes{row.today, row.today};
    for (std::size_t r = 0; r < static_cast<std::size_t>(Route::Count); ++r) {
        const auto route = static_cast<Route>(r);
        if (route != row.today && Has(row.listed, route)) {
            routes[1] = route;
            break;
        }
    }
    return routes;
}

/// The routes a session runs (the drain sites as one mask, bit = DrainSite) and the refusals behind it.
struct Selection {
    std::uint32_t drain_e{};  ///< drain sites whose route is e
    bool carried_post{};      ///< the carried draw is posted
    [[nodiscard]] Route Of(Entry entry) const {
        const std::size_t index = static_cast<std::size_t>(entry);
        if (index < DrainSiteCount) {
            return (drain_e >> index) & 1U ? Route::E : Route::EThenR;
        }
        if (entry == Entry::CarriedDraw) {
            return carried_post ? Route::Post : Route::Lend;
        }
        return RowOf(entry).today;
    }
    [[nodiscard]] bool operator==(const Selection&) const = default;
};

/// What Choose made of one asked route.
struct Choice {
    Route route;               ///< what runs
    std::optional<std::string> error; ///< set when the asked route was refused (then `route` is today's)
};

/// One row's asked route: today's when it is not listed or not implemented, with the error that says so.
[[nodiscard]] inline Choice Choose(Entry entry, Route asked) {
    const Row& row = RowOf(entry);
    if (!Has(row.listed, asked)) {
        return {row.today, "route_" + std::string{row.name} + "=" + std::string{RouteName(asked)} +
                               ": route not listed for this entry; keeps " + std::string{RouteName(row.today)}};
    }
    if (!Has(row.implemented, asked)) {
        return {row.today, "route_" + std::string{row.name} + "=" + std::string{RouteName(asked)} +
                               ": route not implemented (" + std::string{row.why} + "); keeps " +
                               std::string{RouteName(row.today)}};
    }
    return {asked, std::nullopt};
}

/// Writes one movable row's route into a selection.
inline void Apply(Selection& selection, Entry entry, Route route) {
    const std::size_t index = static_cast<std::size_t>(entry);
    if (index < DrainSiteCount) {
        const std::uint32_t bit = 1U << index;
        selection.drain_e = route == Route::E ? (selection.drain_e | bit) : (selection.drain_e & ~bit);
    } else if (entry == Entry::CarriedDraw) {
        selection.carried_post = route == Route::Post;
    }
}

/// The session's routes as the rasterizer installed them (render_thread=on only; all today's otherwise). Relaxed loads:
/// written once by the rasterizer before the split's threads drain through it, cleared when it goes.
struct Active {
    std::atomic<std::uint32_t> drain_e{0};
    std::atomic<bool> carried_post{false};
    void Install(const Selection& selection) {
        drain_e.store(selection.drain_e, std::memory_order_relaxed);
        carried_post.store(selection.carried_post, std::memory_order_relaxed);
    }
    void Clear() {
        Install({});
    }
    [[nodiscard]] Selection Get() const {
        return {drain_e.load(std::memory_order_relaxed), carried_post.load(std::memory_order_relaxed)};
    }
    /// The front's drain at `site` waits for E only (one relaxed load per drain).
    [[nodiscard]] bool DrainWaitsForEOnly(std::uint32_t site) const {
        return site < DrainSiteCount && ((drain_e.load(std::memory_order_relaxed) >> site) & 1U) != 0;
    }
    [[nodiscard]] bool CarriedPosted() const {
        return carried_post.load(std::memory_order_relaxed);
    }
};
inline Active active;

/// "drain_x=e, carried_draw=post" for the routes not at today's ("all at today's" when none): the log line of the
/// rasterizer's start.
[[nodiscard]] inline std::string Describe(const Selection& selection) {
    std::string text;
    for (const Entry entry : kMovable) {
        const Route route = selection.Of(entry);
        if (route == RowOf(entry).today) {
            continue;
        }
        text += (text.empty() ? "" : ", ") + std::string{RowOf(entry).name} + "=" + std::string{RouteName(route)};
    }
    return text.empty() ? std::string{"all at today's"} : text;
}

/// The "Routes (BAL)" line's counters (statistics on only). Relaxed: the front, E and R write them.
struct Counters {
    /// Front drains by site, and the ticks the front then waited for R: at the drain (route e-r), or later at its first
    /// rasterizer entry that caught R up while it stood in for a drained E (route e).
    std::array<std::atomic<std::uint64_t>, DrainSiteCount> drains{}, drain_r_ticks{}, later_waits{}, later_r_ticks{};
    /// The carried draw: posted, lent (E parked; the reason is in the Render thread line), and E's parked ticks.
    std::atomic<std::uint64_t> carried_posted{}, carried_lent{}, carried_lent_ticks{};

    struct Snapshot {
        std::array<std::uint64_t, DrainSiteCount> drains{}, drain_r_ticks{}, later_waits{}, later_r_ticks{};
        std::uint64_t carried_posted{}, carried_lent{}, carried_lent_ticks{};
    };
    [[nodiscard]] Snapshot Take() {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Snapshot s;
        for (std::size_t i = 0; i < DrainSiteCount; ++i) {
            s.drains[i] = take(drains[i]);
            s.drain_r_ticks[i] = take(drain_r_ticks[i]);
            s.later_waits[i] = take(later_waits[i]);
            s.later_r_ticks[i] = take(later_r_ticks[i]);
        }
        s.carried_posted = take(carried_posted);
        s.carried_lent = take(carried_lent);
        s.carried_lent_ticks = take(carried_lent_ticks);
        return s;
    }
    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) {
        counter.fetch_add(value, std::memory_order_relaxed);
    }
};
inline Counters counters;

/// The "Routes (BAL, draw-path-plan 32.160)" line: per row with work in the window, its route, its count per second and,
/// for the wait routes, the time waited for R (spin plus sleep, ms per second). `catch_ups` and `catch_up_ticks` are the
/// Render thread line's E catch-ups by CatchUpSite (render_view.h), in the operations' row order.
[[nodiscard]] inline std::string FormatLine(const Counters::Snapshot& s, const Selection& selection,
                                            std::span<const std::uint64_t> catch_ups,
                                            std::span<const std::uint64_t> catch_up_ticks, double seconds,
                                            double ticks_per_us) {
    using ShaderBuildStats::Fixed;
    const auto per_second = [&](std::uint64_t value) {
        return Fixed(seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0, 0) + "/s";
    };
    const auto ms_per_second = [&](std::uint64_t ticks) {
        return Fixed(ticks_per_us > 0.0 && seconds > 0.0 ? static_cast<double>(ticks) / ticks_per_us / 1000.0 / seconds
                                                         : 0.0,
                     1);
    };
    std::string line = "Routes (BAL, draw-path-plan 32.160): front drains (R wait spin + sleep, ms/s):";
    bool any = false;
    for (std::size_t i = 0; i < DrainSiteCount; ++i) {
        if (s.drains[i] == 0 && s.later_waits[i] == 0) {
            continue;
        }
        const auto entry = static_cast<Entry>(i);
        line += std::string{any ? ", " : " "} + std::string{RowOf(entry).name} + " " +
                std::string{RouteName(selection.Of(entry))} + " " + per_second(s.drains[i]) + " R " +
                ms_per_second(s.drain_r_ticks[i]);
        if (s.later_waits[i] != 0) {
            line += " (later " + per_second(s.later_waits[i]) + " " + ms_per_second(s.later_r_ticks[i]) + ")";
        }
        any = true;
    }
    if (!any) {
        line += " none";
    }
    line += "; E caught R up, route e (waits/s, ms/s):";
    any = false;
    for (std::size_t i = 0; i < OperationCount && i < catch_ups.size() && i < catch_up_ticks.size(); ++i) {
        if (catch_ups[i] == 0 && catch_up_ticks[i] == 0) {
            continue;
        }
        line += std::string{any ? ", " : " "} + std::string{kTable[FirstOperation + i].name} + " " +
                per_second(catch_ups[i]) + " " + ms_per_second(catch_up_ticks[i]);
        any = true;
    }
    if (!any) {
        line += " none";
    }
    line += "; carried_draw " + std::string{RouteName(selection.Of(Entry::CarriedDraw))} + ": posted " +
            per_second(s.carried_posted) + ", lent " + per_second(s.carried_lent) + " (E parked " +
            ms_per_second(s.carried_lent_ticks) + " ms/s)";
    return line;
}

} // namespace VideoCommon::RenderRoute

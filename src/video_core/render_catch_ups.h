// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace VideoCommon::RenderCatchUps {

// Experiment (policy render_catch_ups, docs/draw-path-plan.md 32.204; AGENTS.md 4.1). With render_thread=on the back
// thread (E) waits for the render thread (R) to play every posted packet before a counter report it runs itself and
// before a memory flush (RasterizerVulkan::CatchUpRender, sites Query and MemoryFlush). Two of those entries depend on
// nothing R still has to record:
//  - a payload release (a puller or 3D semaphore release, QueryType::Payload) that the query cache publishes at once on
//    E: no delayed fence (FenceManager::SignalFenceCoalesced runs it in place), no fenced landing (release_landing), no
//    accurate query ordering (the early publication of a report that is not a fence). It writes a constant to guest
//    memory and touches only the payload streamer, E's own, and the cache's address map under its mutex; what could
//    order it after R is a report of another counter at its word: one posted or carried (the posted report marks) or
//    one registered (the address map: its query lives in a streamer R may be growing);
//  - a memory flush whose pages hold nothing the flush would download nor anything a posted packet will write there:
//    no posted or carried report (marks), no page that ever held an image (marks, set by the texture cache), no render
//    target of a posted draw (marks; kept only with macro_query_reads=stale, and certain), no byte the GPU wrote through
//    the buffer cache (the session's GPU-written pages, fed only with gpu_written_lists), no registered report.
// Modes:
//   all     as before: every such entry catches R up.
//   cut     the two entries above go on without the catch-up (no wait, no carried drain, no view sync).
//   verify  decides as cut, catches up as all, and compares: the release's word must not hold a report of another
//           counter after the catch-up; the flush's bytes must be the same after the catch-up and the flush, and no
//           cache may hold GPU data there. A difference is counted and logged (must be 0).
// This header is pure: the two decisions, the counters and the line.

/// The policy's modes, in the order of Core::Policy::RenderCatchUps.
enum class Mode : std::uint8_t { All = 0, Cut = 1, Verify = 2 };

/// What a release gets: Cut, or the first reason it goes through the catch-up.
enum class Release : std::uint8_t {
    Cut,
    Halted,           ///< R failed: the catch-up throws
    NotPayload,       ///< another counter (a samples report the budget refused, a reset): its streamer is R's
    NoAddress,        ///< the GPU address does not translate
    LandingFenced,    ///< release_landing=fenced: the report is a fence operation of its own
    FenceDelayed,     ///< a fence report with delayed fences: a real fence (the scheduler)
    OrderingAccurate, ///< not a fence, accurate query ordering: a sync operation of the fence manager
    PostedReport,     ///< a posted or carried report marks the word's page
    ForeignReport,    ///< a registered report of another counter holds the word
    Count,
};
inline constexpr std::size_t kReleaseKinds = static_cast<std::size_t>(Release::Count);

struct ReleaseInputs {
    bool fatal_halt{};
    bool payload{};           ///< QueryType::Payload
    bool address{};           ///< the device address is known
    bool landing_fenced{};    ///< release_landing=fenced
    bool is_fence{};          ///< QueryPropertiesFlags::IsAFence
    bool fences_delayed{};    ///< the fence behaviour delays fences (the setting FenceManager reads)
    bool ordering_accurate{}; ///< HighAccuracyPart::QueryOrdering
    bool posted_report{};     ///< RenderPages::Marks::AnyQuery over the report's bytes
};

/// The release's verdict. `foreign_report()` (the address map, under the query cache's mutex) is asked last, only when
/// everything else lets the release through.
template <class ForeignReport>
[[nodiscard]] Release DecideRelease(const ReleaseInputs& in, ForeignReport&& foreign_report) {
    if (in.fatal_halt) {
        return Release::Halted;
    }
    if (!in.payload) {
        return Release::NotPayload;
    }
    if (!in.address) {
        return Release::NoAddress;
    }
    if (in.landing_fenced) {
        return Release::LandingFenced;
    }
    if (in.is_fence ? in.fences_delayed : in.ordering_accurate) {
        return in.is_fence ? Release::FenceDelayed : Release::OrderingAccurate;
    }
    if (in.posted_report) {
        return Release::PostedReport;
    }
    if (foreign_report()) {
        return Release::ForeignReport;
    }
    return Release::Cut;
}

/// What a flush gets: Cut, or the first reason it goes through the catch-up.
enum class Flush : std::uint8_t {
    Cut,
    Halted,           ///< R failed: the catch-up throws
    Empty,            ///< no address or no size: as before (nothing to decide)
    ListsNotFed,      ///< gpu_written_lists off: the GPU-written pages are not kept
    TargetsUnmarked,  ///< macro_query_reads=exact: the render targets of posted draws are not marked
    MarkingUncertain, ///< a posted draw's targets could not all be marked
    PostedReport,     ///< a posted or carried report marks a page
    Image,            ///< a page holds or held an image
    RenderTarget,     ///< a page holds or held a render target of a posted draw or clear
    GpuWritten,       ///< the GPU wrote a page through the buffer cache
    RegisteredReport, ///< a registered report lies in the range
    Count,
};
inline constexpr std::size_t kFlushKinds = static_cast<std::size_t>(Flush::Count);

struct FlushInputs {
    bool fatal_halt{};
    bool empty{};             ///< address 0 or size 0
    bool lists_fed{};         ///< the session's GPU-written pages are fed (gpu_written_lists cut or indirect)
    bool targets_marked{};    ///< posted draws mark their render targets (macro_query_reads=stale)
    bool marking_uncertain{}; ///< PostedDraws::rt_marking_uncertain
    bool posted_report{};     ///< RenderPages::Marks::AnyQuery
    bool image{};             ///< RenderPages::Marks::AnyImage
    bool render_target{};     ///< RenderPages::Marks::AnyRenderTarget
    bool gpu_written{};       ///< SessionGpuWrittenPages().Any
};

/// The flush's verdict. `registered_report()` (the query cache's address map, under its mutex) is asked last.
template <class RegisteredReport>
[[nodiscard]] Flush DecideFlush(const FlushInputs& in, RegisteredReport&& registered_report) {
    if (in.fatal_halt) {
        return Flush::Halted;
    }
    if (in.empty) {
        return Flush::Empty;
    }
    if (!in.lists_fed) {
        return Flush::ListsNotFed;
    }
    if (!in.targets_marked) {
        return Flush::TargetsUnmarked;
    }
    if (in.marking_uncertain) {
        return Flush::MarkingUncertain;
    }
    if (in.posted_report) {
        return Flush::PostedReport;
    }
    if (in.image) {
        return Flush::Image;
    }
    if (in.render_target) {
        return Flush::RenderTarget;
    }
    if (in.gpu_written) {
        return Flush::GpuWritten;
    }
    if (registered_report()) {
        return Flush::RegisteredReport;
    }
    return Flush::Cut;
}

/// What the caller does with a verdict in a mode.
enum class Action : std::uint8_t {
    CatchUp, ///< as before
    Skip,    ///< cut: go on without the catch-up
    Verify,  ///< verify: catch up as before, then compare what the cut would have done
};
[[nodiscard]] constexpr Action ActionOf(Mode mode, bool cut) noexcept {
    if (!cut || mode == Mode::All) {
        return Action::CatchUp;
    }
    return mode == Mode::Cut ? Action::Skip : Action::Verify;
}

/// The largest flush whose bytes verify compares (larger ones are counted as not compared).
inline constexpr std::uint64_t kVerifyBytes = 64 * 1024;
/// How many differences are logged one by one.
inline constexpr std::uint64_t kLoggedDifferences = 16;

/// The counters (relaxed). The rates only with the line's statistics level; the verify counts always in verify.
struct Counters {
    std::array<std::atomic<std::uint64_t>, kReleaseKinds> release{}; ///< verdicts (Cut first)
    std::array<std::atomic<std::uint64_t>, kFlushKinds> flush{};
    std::atomic<std::uint64_t> release_cut_behind{}; ///< cut releases with R behind (a wait avoided)
    std::atomic<std::uint64_t> flush_cut_behind{};
    std::atomic<std::uint64_t> compared{};      ///< verify: cut verdicts compared after the catch-up
    std::atomic<std::uint64_t> not_compared{};  ///< verify: flushes over kVerifyBytes (only the caches' answers)
    std::atomic<std::uint64_t> differences{};   ///< verify: the cut would have changed what follows (must be 0)
    std::atomic<std::uint64_t> differences_total{}; ///< since the process started (never taken)
};
struct Totals {
    std::array<std::uint64_t, kReleaseKinds> release{};
    std::array<std::uint64_t, kFlushKinds> flush{};
    std::uint64_t release_cut_behind{}, flush_cut_behind{}, compared{}, not_compared{}, differences{},
        differences_total{};
    [[nodiscard]] bool Alarm() const noexcept {
        return differences != 0;
    }
};
[[nodiscard]] inline Totals Take(Counters& c) {
    const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
    Totals t;
    for (std::size_t i = 0; i < kReleaseKinds; ++i) {
        t.release[i] = take(c.release[i]);
    }
    for (std::size_t i = 0; i < kFlushKinds; ++i) {
        t.flush[i] = take(c.flush[i]);
    }
    t.release_cut_behind = take(c.release_cut_behind);
    t.flush_cut_behind = take(c.flush_cut_behind);
    t.compared = take(c.compared);
    t.not_compared = take(c.not_compared);
    t.differences = take(c.differences);
    t.differences_total = c.differences_total.load(std::memory_order_relaxed);
    return t;
}

/// Counts a verdict (`rates`: the line's statistics level) and whether R was behind when it was cut.
inline void NoteRelease(Counters& c, Release verdict, bool behind, bool rates) {
    if (!rates) {
        return;
    }
    c.release[static_cast<std::size_t>(verdict)].fetch_add(1, std::memory_order_relaxed);
    if (verdict == Release::Cut && behind) {
        c.release_cut_behind.fetch_add(1, std::memory_order_relaxed);
    }
}
inline void NoteFlush(Counters& c, Flush verdict, bool behind, bool rates) {
    if (!rates) {
        return;
    }
    c.flush[static_cast<std::size_t>(verdict)].fetch_add(1, std::memory_order_relaxed);
    if (verdict == Flush::Cut && behind) {
        c.flush_cut_behind.fetch_add(1, std::memory_order_relaxed);
    }
}
/// Verify, after the comparison of a cut verdict: counts it; on a difference, whether to log it.
[[nodiscard]] inline bool NoteCompared(Counters& c, bool differs) {
    c.compared.fetch_add(1, std::memory_order_relaxed);
    if (!differs) {
        return false;
    }
    c.differences.fetch_add(1, std::memory_order_relaxed);
    return c.differences_total.fetch_add(1, std::memory_order_relaxed) < kLoggedDifferences;
}

[[nodiscard]] constexpr const char* ModeName(Mode mode) noexcept {
    switch (mode) {
    case Mode::Cut:
        return "cut";
    case Mode::Verify:
        return "verify";
    case Mode::All:
        break;
    }
    return "all";
}

inline constexpr std::array<const char*, kReleaseKinds> kReleaseNames{
    "cut",          "halted",          "not payload", "no address",        "fenced landing",
    "delayed fence", "accurate ordering", "posted report", "other counter's report"};
inline constexpr std::array<const char*, kFlushKinds> kFlushNames{
    "cut",           "halted",       "empty", "lists not fed", "targets not marked", "marking uncertain",
    "posted report", "image page",   "render target", "GPU-written page", "registered report"};

[[nodiscard]] inline std::string Format(const Totals& t, double seconds, Mode mode) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(0);
    const auto rate = [&](std::uint64_t value) { return seconds > 0 ? static_cast<double>(value) / seconds : 0.0; };
    out << "Render catch-ups (render_catch_ups=" << ModeName(mode) << "): releases cut " << rate(t.release[0])
        << "/s (R behind " << rate(t.release_cut_behind) << "/s), caught up by reason:";
    for (std::size_t i = 1; i < kReleaseKinds; ++i) {
        out << (i == 1 ? " " : ", ") << kReleaseNames[i] << ' ' << rate(t.release[i]) << "/s";
    }
    out << "; flushes cut " << rate(t.flush[0]) << "/s (R behind " << rate(t.flush_cut_behind)
        << "/s), caught up by reason:";
    for (std::size_t i = 1; i < kFlushKinds; ++i) {
        out << (i == 1 ? " " : ", ") << kFlushNames[i] << ' ' << rate(t.flush[i]) << "/s";
    }
    out << "; verify: compared " << rate(t.compared) << "/s, flushes over " << kVerifyBytes / 1024
        << " KiB not compared " << rate(t.not_compared) << "/s, differences (must be 0) " << t.differences
        << " in the window, " << t.differences_total << " in total";
    return out.str();
}

} // namespace VideoCommon::RenderCatchUps

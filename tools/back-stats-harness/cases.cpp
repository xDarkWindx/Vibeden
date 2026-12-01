// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Stats-B1 (docs/back-thread-split-plan.md 3.25) and the levels of the report (3.29, 3.30): the REAL BackStats::Report and
// BeginSession of
// src/video_core/back_thread_stats.cpp (the .cpp itself is included, so the test also reaches the window clock in its
// anonymous namespace and ages it instead of sleeping four seconds), with the log captured: the only symbol the file
// leaves undefined here is Common::Log::FmtLogMessageImpl, defined below. Two sessions in one process; interval
// counters left over at the end of the first; the first windowed report of the second. Levels: the real parser
// (video_core/back_stats_selection.h), the lines each level prints, the eight alarms, the header and the announcement,
// and one basic report written in log format and read by tools/perf-report (BACK_STATS_ROOT is the repository).

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <regex>
#include <thread>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <unistd.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>

#include "common/thread_budget.cpp"
#include "video_core/back_thread_stats.cpp"

namespace {
std::vector<std::string> captured_lines;
std::vector<std::string> captured_functions;
std::vector<Common::Log::Level> captured_levels;
} // namespace

namespace Common::Log {
void FmtLogMessageImpl(Class, Level level, const char*, unsigned int, const char* function, fmt::string_view format,
                       const fmt::format_args& args) {
    captured_lines.push_back(fmt::vformat(format, args));
    captured_functions.emplace_back(function);
    captured_levels.push_back(level);
}
} // namespace Common::Log

namespace {
using namespace VideoCommon;
using namespace VideoCommon::BackStats;

constexpr u64 TOP_ADDRESS = 0xabc000;

/// The selection the real report runs with, as the variable would give it (on, through the real parser).
void UseSelection(const char* value) {
    selection = BackStatsSelection::FromVariable(value, Core::StatsEnvEnabled(value));
    probe_lines = BackStatsSelection::ProbeBits(selection);
}

/// The interval counters the report reads, set to a known multiple `scale` of a base activity. Kinds that the report
/// treats differently: a rate (Take / seconds), a ratio of two Takes, a count printed as it is (the mesh line takes its
/// own counters), a peak, an array element, a draw-thread field, the table of repeated register writes, and the
/// resends of an image (which carry the interval id of the "most resent" record).
void Load(u64 scale, bool top_record) {
    Add(shared.fences_signaled, 10 * scale);
    Add(shared.sample_reports, 20 * scale);
    Add(shared.finish.count, 50 * scale);
    Add(shared.images_deleted_by[1], 10 * scale);
    shared.astc_temporary_in_flight_peak.store(4096 * scale * 1024, std::memory_order_relaxed);
    Add(shared.gpu_modified_queries, 100 * scale);
    Add(shared.gpu_modified_true, 50 * scale);
    Add(MeshStats::Get().task_pipelines, scale);
    Add(shared.image_upload_resent_n, 10 * scale);
    draw_thread.draws += 10 * scale;
    for (u64 i = 0; i < 10 * scale; ++i) {
        NoteRegisterWrite(0xc00, true);
    }
    if (top_record) {
        // The record of the image resent most, valid for the interval the report is about to end.
        shared.image_upload_top_address.store(TOP_ADDRESS, std::memory_order_relaxed);
        shared.image_upload_top_n.store(9, std::memory_order_relaxed);
        shared.image_upload_top_interval.store(shared.image_upload_interval.load(std::memory_order_relaxed),
                                               std::memory_order_relaxed);
    }
}

/// Ages the open window by ten seconds, so that Report's four-second rule passes and the divisor is known.
void Age() {
    window_time -= std::chrono::seconds{10};
    window_stamp = window_stamp > 30'000'000'000ULL ? window_stamp - 30'000'000'000ULL : 1;
}

/// The device-memory source of the report under test (the renderer's accessor on a real run); null: none.
VideoMemoryQuery report_query = nullptr;
void* report_context = nullptr;

std::vector<std::string> RunReport() {
    captured_lines.clear();
    captured_functions.clear();
    captured_levels.clear();
    Report(report_query, report_context);
    return captured_lines;
}

std::string Find(const std::vector<std::string>& lines, const std::string& prefix) {
    for (const std::string& line : lines) {
        if (line.rfind(prefix, 0) == 0) {
            return line;
        }
    }
    return {};
}

bool Contains(const std::string& line, const std::string& text) {
    return line.find(text) != std::string::npos;
}

/// Every field Load sets, as the report prints it when the interval held `scale` times the base activity over ten
/// seconds (and `top` is whether the record of the most resent image may be shown).
void CheckLoad(const std::vector<std::string>& lines, u64 scale, bool top) {
    REQUIRE_FALSE(lines.empty());
    CHECK(Contains(Find(lines, "Fences:"), fmt::format("; fences {}/s;", scale)));
    CHECK(Contains(Find(lines, "Sample segments (7.5.32):"), fmt::format("reports {}/s;", 2 * scale)));
    CHECK(Contains(Find(lines, "Back thread waits:"), fmt::format("Finish {}.0/s", 5 * scale)));
    CHECK(Contains(Find(lines, "View resolution (P8):"), fmt::format("deleted by: the collector {}/s,", scale)));
    CHECK(Contains(Find(lines, "Upload path (P8, metric 13):"), fmt::format("in flight {} KiB,", 4096 * scale)));
    CHECK(Contains(Find(lines, "Back thread tables and ranges:"),
                   fmt::format("IsRegionGpuModified {}/s, true 50.0%", 10 * scale)));
    CHECK(Contains(Find(lines, "[Mesh]"), fmt::format("pipelines: task {}, mesh 0", scale)));
    CHECK(Contains(Find(lines, "Back thread: "), fmt::format("Back thread: {} draws/s;", scale)));
    CHECK(Contains(Find(lines, "Register writes applied"), fmt::format("Methods repeated most, per s: 0xc00: {}.", scale)));
    CHECK(Contains(Find(lines, "View resolution (P8):"), fmt::format("images resent {}/s,", scale)));
    const std::string view = Find(lines, "View resolution (P8):");
    if (top) {
        CHECK(Contains(view, fmt::format("the most resent {:#x} ", TOP_ADDRESS)));
    } else {
        CHECK(Contains(view, "the most resent 0x0 "));
    }
}

/// The same fields when nothing happened in the interval.
void CheckQuiet(const std::vector<std::string>& lines) {
    REQUIRE_FALSE(lines.empty());
    CHECK(Contains(Find(lines, "Fences:"), "; fences 0/s;"));
    CHECK(Contains(Find(lines, "Sample segments (7.5.32):"), "reports 0/s;"));
    CHECK(Contains(Find(lines, "Back thread waits:"), "Finish 0.0/s"));
    CHECK(Contains(Find(lines, "View resolution (P8):"), "deleted by: the collector 0/s,"));
    CHECK(Contains(Find(lines, "Upload path (P8, metric 13):"), "in flight 0 KiB,"));
    CHECK(Contains(Find(lines, "Back thread tables and ranges:"), "IsRegionGpuModified 0/s, true 0.0%"));
    CHECK(Contains(Find(lines, "[Mesh]"), "pipelines: task 0, mesh 0"));
    CHECK(Contains(Find(lines, "Back thread: "), "Back thread: 0 draws/s;"));
    CHECK(Contains(Find(lines, "Register writes applied"), "Methods repeated most, per s: none."));
    CHECK(Contains(Find(lines, "View resolution (P8):"), "images resent 0/s,"));
    CHECK(Contains(Find(lines, "View resolution (P8):"), "the most resent 0x0 "));
}

/// The first game: a drain, a window with activity (so that the harness is shown to read the lines), then activity
/// that arrives after the last report and is still there when the game ends.
void FirstGame(u64 residue) {
    BeginSession();
    CHECK(RunReport().empty()); // the first report of a session opens the window and prints nothing
    Load(2, true);
    Age();
    CheckLoad(RunReport(), 2, true);
    Load(residue, true);
}

std::vector<std::string> LineHeads(const std::vector<std::string>& lines) {
    std::vector<std::string> heads;
    for (const std::string& line : lines) {
        heads.push_back(line.substr(0, 24));
    }
    return heads;
}
} // namespace

TEST_CASE("BackStats session: the first report of a session prints nothing and opens the window", "[back-stats]") {
    UseSelection("3"); // the cases of Stats-B1 run at level full
    BeginSession();
    CHECK(window_stamp == 0);
    Load(5, true);
    const std::vector<std::string> lines = RunReport();
    CHECK(lines.empty());
    CHECK(window_stamp != 0);
    CHECK(draw_thread.draws == 0); // the window opens with a fresh draw thread record, as it always did
    // A report before four seconds have passed prints nothing and keeps the window.
    const auto opened = window_time;
    CHECK(RunReport().empty());
    CHECK(window_time == opened);
}

TEST_CASE("BackStats session: the first window of the second game has none of the residue of the first", "[back-stats]") {
    UseSelection("3"); // the cases of Stats-B1 run at level full
    FirstGame(7);
    BeginSession();
    CHECK(RunReport().empty());
    Age();
    CheckQuiet(RunReport());
}

TEST_CASE("BackStats session: the first window of the second game says exactly its own activity", "[back-stats]") {
    UseSelection("3"); // the cases of Stats-B1 run at level full
    FirstGame(7);
    BeginSession();
    CHECK(RunReport().empty());
    Load(3, false);
    Age();
    CheckLoad(RunReport(), 3, false);
    // The next window of the same game is the usual one: only what happened since.
    Load(1, false);
    Age();
    CheckLoad(RunReport(), 1, false);
}

TEST_CASE("BackStats session: a process total read by difference crosses the sessions unzeroed", "[back-stats]") {
    UseSelection("3"); // the cases of Stats-B1 run at level full
    shared.delivered_buffer_bytes_total.store(12345, std::memory_order_relaxed);
    shared.delivered_image_guest_bytes_total.store(678, std::memory_order_relaxed);
    shared.delivered_query_batches_total.store(9, std::memory_order_relaxed);
    shared.frame.store(77, std::memory_order_relaxed);
    DiscardWatch::counters.cover_alarms.store(3, std::memory_order_relaxed);
    FirstGame(7);
    BeginSession();
    CHECK(RunReport().empty());
    Age();
    CheckQuiet(RunReport());
    CHECK(shared.delivered_buffer_bytes_total.load() == 12345);
    CHECK(shared.delivered_image_guest_bytes_total.load() == 678);
    CHECK(shared.delivered_query_batches_total.load() == 9);
    CHECK(shared.frame.load() == 77);
    CHECK(DiscardWatch::counters.cover_alarms.load() == 3);
}

TEST_CASE("BackStats session: the GPU-written list indicators of the first game do not reach the second (CL-D5)",
          "[back-stats]") {
    // docs/gpu-produced-data-plan.md 15.25 item 7: known list pages and provenance intervals are levels the report reads,
    // not counts it takes; the second game's buffer cache starts with none.
    UseSelection("3");
    FirstGame(7);
    shared.gpu_lists.known_pages.store(1000, std::memory_order_relaxed);
    shared.gpu_lists.word_intervals.store(50, std::memory_order_relaxed);
    BeginSession();
    CHECK(RunReport().empty());
    Age();
    const std::vector<std::string> lines = RunReport();
    CHECK(Contains(Find(lines, "GPU-written command lists (15.13):"), "list pages known 0;"));
    CHECK(Contains(Find(lines, "GPU-written command lists, registry"), ", 0 intervals"));
}

TEST_CASE("BackStats session: a normal report keeps its lines, their order and the function that logs them",
          "[back-stats]") {
    UseSelection("3"); // the cases of Stats-B1 run at level full
    FirstGame(7);
    // The windowed report of the first game, then that of the second after its drain: same lines, same order.
    BeginSession();
    CHECK(RunReport().empty());
    Load(1, false);
    Age();
    const std::vector<std::string> second = RunReport();
    CHECK(second.size() > 20);
    for (const std::string& function : captured_functions) {
        CHECK(function == "Report");
    }
    BeginSession();
    CHECK(RunReport().empty());
    Load(1, false);
    Age();
    const std::vector<std::string> third = RunReport();
    CHECK(LineHeads(third) == LineHeads(second));
    CHECK(third.size() == second.size());
}

// ---- Levels and groups of the report (docs/back-thread-split-plan.md 3.29 and 3.30) ----------------------------------

namespace {
using BackStatsSelection::Group;
using BackStatsSelection::Level;

/// The lines of a report at level full, in their order, with the group and level of the table of 3.29 point 3 (the
/// [ListDiag] lines are absent: EDEN_LIST_DIAG is off here). The oracle of the cases below, written from the design.
struct ExpectedLine {
    const char* head;
    Level level;
    Group group;
};
const std::array<ExpectedLine, 72> LINES{{
    {"Download staging:", Level::Full, Group::Upload},
    {"Back thread: ", Level::Basic, Group::Perf},
    {"Threads: ", Level::Basic, Group::Perf}, // 3.38: from Common::ThreadBudget, the report's own reader
    {"Work outcomes:", Level::Medium, Group::Work},
    {"Draw ends (D4):", Level::Medium, Group::Work},
    {"Composite off-owner:", Level::Full, Group::Split},
    {"Back thread draw spans", Level::Medium, Group::Perf}, // 3.38: the spans are measured from the medium level
    {"Texture spans by compact table (V10.3 item 3", Level::Full, Group::Textures},
    {"Draw sides (PD-0, draw-path-plan 24)", Level::Full, Group::Perf},
    // 10.129 B1 and W1: printed at every level while posted_blit is not off and wfi_guest_sync is not refuse (the defaults
    // are on and carry since 45ed15dc and 86201417), so they follow the Threads line at level 1 and the draw lines above.
    {"Posted blit (docs/critical-path-study.md 10.129 B1", Level::Basic, Group::Perf},
    {"WFI guest sync (docs/critical-path-study.md 10.129 W1", Level::Basic, Group::Perf},
    {"Back thread ring", Level::Full, Group::Engine},
    {"Back thread ring by engine (V10.3", Level::Full, Group::Engine},
    {"Fences:", Level::Medium, Group::Queries},
    {"Back thread descriptors:", Level::Full, Group::Descriptors},
    {"Draw coherence with the last use", Level::Full, Group::Descriptors},
    {"Draw storage simulation (DP0)", Level::Full, Group::Descriptors},
    {"Back thread tables and ranges:", Level::Medium, Group::Textures},
    {"Single records (S13c):", Level::Medium, Group::Textures},
    {"View resolution (P8):", Level::Full, Group::Textures},
    {"Video memory:", Level::Basic, Group::Textures},
    {"Collector reach (VM-1):", Level::Medium, Group::Textures},
    {"Video memory by class (VM-0,", Level::Medium, Group::Textures},
    {"Upload path (P8, metric 13):", Level::Full, Group::Upload},
    {"New images from a join", Level::Full, Group::Upload},
    {"Register writes applied", Level::Full, Group::Engine},
    {"Front macro writes, 3D engine (V10.3", Level::Full, Group::Engine},
    {"Macro memory read simulation (MD-0,", Level::Full, Group::Engine},
    {"Native storage bindings (7.9.2):", Level::Medium, Group::Storage},
    {"Fast uniform copies (V10.3 item 2)", Level::Full, Group::Storage},
    {"Unified memory eligibility (UM-1)", Level::Full, Group::Storage},
    {"Compute write order (S16.44):", Level::Medium, Group::Storage},
    {"Native storage windows (7.9.19):", Level::Full, Group::Storage},
    {"Sample segments (7.5.32):", Level::Medium, Group::Queries},
    {"Back thread waits:", Level::Basic, Group::Perf},
    {"GPU waits off the back thread by origin (GW,", Level::Full, Group::Held},
    {"Vulkan worker:", Level::Basic, Group::Perf},
    {"Split drains by caller", Level::Medium, Group::Split},
    {"Front wake (SL-1,", Level::Medium, Group::Split},
    {"Release landing (SL-2,", Level::Medium, Group::Split},
    // The read back lines print with native_read_back other than fence (early: trap-early and trap-early-check);
    // trap-early is the default since docs/draw-path-plan.md 32.215.
    {"Read back (native_read_back=", Level::Medium, Group::Storage},
    {"Read back wait (native_read_back=", Level::Medium, Group::Storage},
    {"Read back early (native_read_back=", Level::Medium, Group::Storage},
    // 10.163 LR1: printed while read_landing is batch, the default since 10.171 item 2.
    {"Read landing (read_landing=batch):", Level::Medium, Group::Storage},
    {"Acquire equal (SL-3,", Level::Medium, Group::Split},
    {"Front release notes (SL-4,", Level::Medium, Group::Split},
    {"Render thread packets (XP-3,", Level::Medium, Group::Split},
    {"Inline upload runs (inline_upload_runs=", Level::Medium, Group::Split},
    {"Forced fence wait tail (NAF-M):", Level::Medium, Group::Split},
    {"GPU-written command lists (15.13):", Level::Basic, Group::Split},
    {"GPU-written command lists, registry (15.9, 15.15):", Level::Full, Group::Split},
    {"Indirect lists (SL-5):", Level::Medium, Group::Split},
    {"Acquire fence waits (D5):", Level::Medium, Group::Split},
    {"[Mesh] pipelines:", Level::Medium, Group::Mesh},
    {"Split handoffs:", Level::Basic, Group::Perf},
    {"Invalidation batches:", Level::Full, Group::Held},
    {"Flush caching batches by origin (V10.3", Level::Full, Group::Held},
    {"Draw shortcuts (draw-path-plan 18.2):", Level::Full, Group::Descriptors},
    {"Quiet invalidations (ID-0):", Level::Full, Group::Held},
    {"Geometry bind memo (BC-G1", Level::Basic, Group::Perf},
    {"QMD reads (qmd_read, QR-1)", Level::Basic, Group::Perf},
    {"Ring shortcuts (draw-path-plan 23):", Level::Full, Group::Held},
    {"Guest CPU writes to cached pages:", Level::Full, Group::Held},
    {"Upload reordering.", Level::Full, Group::Upload},
    {"Dirty 2 KiB crossings:", Level::Full, Group::Held},
    {"held_write_grain", Level::Full, Group::Held},
    {"Held pieces by size and alignment", Level::Full, Group::Held},
    {"Cache locks:", Level::Medium, Group::Perf}, // 3.38: the lock timers run from the medium level
    {"Lock waits by guest core (11.1;", Level::Full, Group::Held},
    {"Held write answers (11.3;", Level::Full, Group::Held},
    {"Guest callbacks by core (draw-path-plan 19):", Level::Medium, Group::Perf}, // 3.38
    {"Shader builds:", Level::Medium, Group::Shaders},
}};

/// A new game at `value`, its drain done: the next RunReport after Age is its first window, with no residue.
void NewGame(const char* value) {
    UseSelection(value);
    BeginSession();
    captured_lines.clear();
    captured_levels.clear();
    REQUIRE(RunReport().empty());
}

std::vector<std::string> Window() {
    Age();
    return RunReport();
}

/// The head of the table each report line starts with ("?" for a line the table does not know), the header excluded, and
/// the line right after it that says how the selection changes the run (3.38; its own case below).
std::vector<std::string> Heads(const std::vector<std::string>& lines) {
    std::vector<std::string> heads;
    for (size_t i = 1; i < lines.size(); ++i) {
        if (i == 1 && lines[i].rfind("Statistics change the run at this level:", 0) == 0) {
            continue;
        }
        std::string head = "?";
        for (const ExpectedLine& line : LINES) {
            if (lines[i].rfind(line.head, 0) == 0) {
                head = line.head;
            }
        }
        heads.push_back(head);
    }
    return heads;
}

std::vector<std::string> ExpectedHeads(const std::function<bool(const ExpectedLine&)>& prints) {
    std::vector<std::string> heads;
    for (const ExpectedLine& line : LINES) {
        if (prints(line)) {
            heads.emplace_back(line.head);
        }
    }
    return heads;
}

bool Has(const std::vector<std::string>& lines, const char* head) {
    return !Find(lines, head).empty();
}
} // namespace

TEST_CASE("BackStats levels: a probe runs only when the line it feeds prints (V10.7)", "[back-stats]") {
    // docs/speed-round.md V10.7: the measures of V10.3 and DP0 feed full lines; at level 1 they must not run.
    UseSelection("1");
    CHECK(Probes(Group::Perf, Level::Basic));
    CHECK_FALSE(Probes(Group::Descriptors, Level::Full));
    CHECK_FALSE(Probes(Group::Engine, Level::Full));
    CHECK_FALSE(Probes(Group::Storage, Level::Medium));
    CHECK_FALSE(Probes(Group::Ungrouped, Level::Basic));
    UseSelection("2");
    CHECK(Probes(Group::Storage, Level::Medium));
    CHECK_FALSE(Probes(Group::Held, Level::Full));
    UseSelection("3");
    CHECK(Probes(Group::Descriptors, Level::Full));
    CHECK(Probes(Group::Held, Level::Full));
    // A group adds its lines of every level, and only its own.
    UseSelection("1,descriptors");
    CHECK(Probes(Group::Descriptors, Level::Full));
    CHECK_FALSE(Probes(Group::Engine, Level::Full));
    CHECK(Probes(Group::Perf, Level::Basic));
    // Off: nothing, at any level.
    UseSelection("0");
    CHECK_FALSE(Probes(Group::Perf, Level::Basic));
    CHECK_FALSE(Probes(Group::Descriptors, Level::Full));
    // Every pair agrees with LinePrints, the report's own choice.
    for (const char* value : {"1", "2", "3", "1,engine,held", "2,textures", "basic,verify"}) {
        UseSelection(value);
        for (std::size_t group = 0; group < BackStatsSelection::GroupCount; ++group) {
            for (const Level level : {Level::Basic, Level::Medium, Level::Full}) {
                INFO(value << " group " << group << " level " << static_cast<int>(level));
                CHECK(Probes(static_cast<Group>(group), level) == LinePrints(static_cast<Group>(group), level));
            }
        }
    }
    UseSelection("3");
}

TEST_CASE("BackStats levels: the parser reads levels, groups and verify in any order", "[back-stats]") {
    using BackStatsSelection::FromVariable;
    const auto read = [](const char* value) { return FromVariable(value, Core::StatsEnvEnabled(value)); };
    for (const auto& [value, level] : std::array<std::pair<const char*, Level>, 6>{{{"1", Level::Basic},
                                                                                   {"basic", Level::Basic},
                                                                                   {"2", Level::Medium},
                                                                                   {"medium", Level::Medium},
                                                                                   {"3", Level::Full},
                                                                                   {"full", Level::Full}}}) {
        INFO(value);
        const auto selection = read(value);
        CHECK(selection.on);
        CHECK(selection.level == level);
        CHECK(selection.groups == 0);
        CHECK_FALSE(selection.verify);
        CHECK(selection.unknown.empty());
        CHECK(BackStatsSelection::Mode(selection) == 1); // "2" is the medium level, not the verification
    }
    // Any order; several levels: the highest; a group adds its bit; verify sets mode 2.
    const auto mixed = read("storage,verify,3,1, mesh ");
    CHECK(mixed.level == Level::Full);
    CHECK(mixed.groups == (BackStatsSelection::Bit(Group::Storage) | BackStatsSelection::Bit(Group::Mesh)));
    CHECK(mixed.verify);
    CHECK(BackStatsSelection::Mode(mixed) == 2);
    CHECK(BackStatsSelection::GroupList(mixed) == "storage,mesh");
    CHECK(BackStatsSelection::Mode(read("2,verify")) == 2);
    CHECK(BackStatsSelection::Mode(read("1,verify")) == 2);
    // On without a level: basic. Every group name is read.
    const auto groups = read("perf,work,storage,textures,upload,queries,split,engine,descriptors,mesh,held,shaders");
    CHECK(groups.level == Level::Basic);
    CHECK(groups.groups == (1u << BackStatsSelection::GroupCount) - 1);
    CHECK(groups.unknown.empty());
    CHECK(read("verify").level == Level::Basic);
    // Parts not recognised are kept for the error line; the rest still counts and the statistics stay on.
    const auto wrong = read("off,true,uplod,2");
    CHECK(wrong.on);
    CHECK(wrong.level == Level::Medium);
    CHECK((wrong.unknown == std::vector<std::string>{"off", "true", "uplod"}));
    CHECK(BackStatsSelection::Mode(wrong) == 1);
    // Off is Core::StatsEnvEnabled, as before the levels: unset, empty and a leading 0.
    for (const char* value : {static_cast<const char*>(nullptr), "", "0", "0,full"}) {
        INFO((value != nullptr ? value : "(unset)"));
        const auto off = read(value);
        CHECK_FALSE(off.on);
        CHECK(BackStatsSelection::Mode(off) == 0);
        CHECK_FALSE(BackStatsSelection::Prints(off, Group::Perf, Level::Basic, true));
    }
}

TEST_CASE("BackStats levels: each level prints the lines of the table, in the order of the full report", "[back-stats]") {
    for (const auto& [value, level, count] : std::array<std::tuple<const char*, Level, size_t>, 3>{
             {{"1", Level::Basic, 11}, {"2", Level::Medium, 40}, {"3", Level::Full, 72}}}) {
        INFO(value);
        NewGame(value);
        const std::vector<std::string> lines = Window();
        const auto expected = ExpectedHeads([level](const ExpectedLine& line) { return line.level <= level; });
        CHECK(expected.size() == count);
        CHECK(Heads(lines) == expected);
        // The header and the lines, and at the full level the line of what the statistics change.
        CHECK(lines.size() == count + (level == Level::Full ? 2 : 1));
    }
    // A group adds all of its lines, of any level, to the level asked.
    NewGame("1,storage");
    const auto expected = ExpectedHeads(
        [](const ExpectedLine& line) { return line.level == Level::Basic || line.group == Group::Storage; });
    CHECK(expected.size() == 20);
    CHECK(Heads(Window()) == expected);
    NewGame("basic,upload,held");
    CHECK(Heads(Window()) == ExpectedHeads([](const ExpectedLine& line) {
              return line.level == Level::Basic || line.group == Group::Upload || line.group == Group::Held;
          }));
}

TEST_CASE("BackStats levels: each of the eight alarms prints its line at the basic level", "[back-stats]") {
    struct Alarm {
        const char* head;
        std::function<void()> trip;
    };
    const std::vector<Alarm> alarms{
        {"Work outcomes:", [] { ++draw_thread.work_outcomes[static_cast<size_t>(WorkOutcomes::Bucket::DrawNoPipeline)]; }},
        {"Work outcomes:", [] { ++draw_thread.work_outcomes[static_cast<size_t>(WorkOutcomes::Bucket::DrawConfigure)]; }},
        {"Work outcomes:", [] { ++draw_thread.work_outcomes[static_cast<size_t>(WorkOutcomes::Bucket::DrawException)]; }},
        {"Work outcomes:", [] { ++draw_thread.work_outcomes[static_cast<size_t>(WorkOutcomes::Bucket::DispatchNoPipeline)]; }},
        {"Work outcomes:", [] { ++draw_thread.work_outcomes[static_cast<size_t>(WorkOutcomes::Bucket::DispatchConfigure)]; }},
        {"Work outcomes:", [] { ++draw_thread.work_outcomes[static_cast<size_t>(WorkOutcomes::Bucket::DispatchGridLimit)]; }},
        {"Work outcomes:", [] { ++draw_thread.work_outcomes[static_cast<size_t>(WorkOutcomes::Bucket::DispatchException)]; }},
        {"Draw ends (D4):",
         [] { ++draw_thread.draw_end.ends[static_cast<size_t>(DrawEndOutcomes::Outcome::ExecutionFailed)]; }},
        {"Composite off-owner:", [] { Add(shared.composite_off_owner, 1); }},
        {"Composite off-owner:", [] { Add(shared.composite_no_owner, 1); }},
        {"Native storage bindings (7.9.2):", [] { NoteBindingMemoMismatch(BindingMemoKind::NativeStorage); }},
        {"Native storage bindings (7.9.2):", [] { NoteBindingMemoMismatch(BindingMemoKind::StorageResolution); }},
        {"Native storage bindings (7.9.2):", [] { NoteBindingMemoMismatch(BindingMemoKind::Uniform); }},
        {"Native storage windows (7.9.19):", [] { Add(shared.native_ssbo_multi_range, 1); }},
        {"[Mesh] pipelines:", [] { MeshStats::Add(MeshStats::Get().pipeline_refusals[1]); }},
        {"[Mesh] pipelines:", [] { MeshStats::Add(MeshStats::Get().draw_refusals[1]); }},
        {"Upload path (P8, metric 13):", [] { Add(shared.astc_transcode_allocation_failures, 1); }},
        {"Acquire fence waits (D5):", [] { Add(shared.fence_wait_unknown, 1); }},
        {"Acquire fence waits (D5):", [] { Add(shared.fence_wait_quiet_bytes, 64); }},
        {"Acquire fence waits (D5):", [] { Add(shared.fence_wait_quiet_batches, 1); }},
    };
    // Counters of the same lines that are not alarms: the line stays out.
    const std::vector<Alarm> quiet{
        {"Work outcomes:", [] { ++draw_thread.work_outcomes[static_cast<size_t>(WorkOutcomes::Bucket::DrawTranslating)]; }},
        {"Draw ends (D4):",
         [] { ++draw_thread.draw_end.ends[static_cast<size_t>(DrawEndOutcomes::Outcome::ConditionFalse)]; }},
        {"Native storage windows (7.9.19):", [] { Add(shared.native_ssbo_extent_unproven, 1); }},
        {"[Mesh] pipelines:", [] { MeshStats::Add(MeshStats::Get().task_pipelines); }},
        {"Acquire fence waits (D5):", [] { Add(shared.fence_wait_quiet, 1); }},
        {"Native storage bindings (7.9.2):", [] { Add(shared.native_ssbo_bindings, 1); }},
    };
    std::vector<std::string> heads;
    for (const Alarm& alarm : alarms) {
        heads.emplace_back(alarm.head);
    }
    std::sort(heads.begin(), heads.end());
    heads.erase(std::unique(heads.begin(), heads.end()), heads.end());
    CHECK(heads.size() == 8);
    for (size_t i = 0; i < alarms.size(); ++i) {
        INFO("alarm " << i << ": " << alarms[i].head);
        NewGame("1");
        CHECK_FALSE(Has(Window(), alarms[i].head)); // zero in the window: out at basic
        alarms[i].trip();
        CHECK(Has(Window(), alarms[i].head)); // above zero: printed at basic
        CHECK_FALSE(Has(Window(), alarms[i].head)); // nothing new in the next window (a process total did not rise)
    }
    for (size_t i = 0; i < quiet.size(); ++i) {
        INFO("not an alarm " << i << ": " << quiet[i].head);
        NewGame("1");
        quiet[i].trip();
        CHECK_FALSE(Has(Window(), quiet[i].head));
    }
}

TEST_CASE("BackStats levels: the per-pipeline Mesh program line follows the group mesh", "[back-stats]") {
    // The decision vk_pipeline_cache.cpp asks for (its wiring there is read, not run).
    UseSelection("1");
    CHECK_FALSE(LinePrints(Group::Mesh, Level::Medium));
    UseSelection("2");
    CHECK(LinePrints(Group::Mesh, Level::Medium));
    UseSelection("1,mesh");
    CHECK(LinePrints(Group::Mesh, Level::Medium));
    UseSelection("1,storage");
    CHECK_FALSE(LinePrints(Group::Mesh, Level::Medium));
    UseSelection("0");
    CHECK_FALSE(LinePrints(Group::Mesh, Level::Medium));
}

TEST_CASE("BackStats levels: a line out of the level is not formatted and leaves its counters; the drain takes them",
          "[back-stats]") {
    // 3.38: the probes of a line run only while it prints (Probes, the same question as Prints), so out of the level its
    // counters stay at zero in a run; the report does not evaluate the line's arguments (its Takes among them). Set here
    // by hand, they stay until a drain or a report that prints the line takes them.
    NewGame("1");
    Add(shared.download_invalidations, 40);  // full level
    Add(shared.fences_signaled, 70);         // medium level
    Add(shared.native_ssbo_extent_unproven, 90);
    const std::vector<std::string> basic = Window();
    CHECK_FALSE(Has(basic, "Download staging:"));
    CHECK_FALSE(Has(basic, "Fences:"));
    CHECK(shared.download_invalidations.load() == 40);
    CHECK(shared.fences_signaled.load() == 70);
    CHECK(shared.native_ssbo_extent_unproven.load() == 90);
    NewGame("3"); // the drain of the new game takes every counter of every line
    CHECK(shared.download_invalidations.load() == 0);
    CHECK(shared.fences_signaled.load() == 0);
    CHECK(shared.native_ssbo_extent_unproven.load() == 0);
    const std::vector<std::string> full = Window();
    CHECK(Find(full, "Download staging:") == "Download staging: 0 non-coherent invalidations/s");
    CHECK(Contains(Find(full, "Fences:"), "; fences 0/s;"));
}

TEST_CASE("BackStats levels: the line after the header says what the statistics change in the run, only when they do",
          "[back-stats]") {
    // 3.38: the probes of the full level of perf, descriptors, textures and storage change what the emulator does.
    const auto second = [](const char* value) {
        NewGame(value);
        const std::vector<std::string> lines = Window();
        return lines.size() > 1 ? lines[1] : std::string{};
    };
    for (const char* value : {"1", "2", "1,held,engine,upload,split,queries,work,mesh,shaders"}) {
        INFO(value);
        CHECK(second(value).rfind("Statistics change the run", 0) == std::string::npos);
    }
    const std::string full = second("3");
    CHECK(full == "Statistics change the run at this level: with render_thread=on, draws are prepared on the back instead "
                  "of being posted");
    CHECK(second("1,storage").rfind("Statistics change the run", 0) == std::string::npos);
    CHECK(second("1,textures") == "Statistics change the run at this level: with render_thread=on, draws are prepared on "
                                  "the back instead of being posted");
    NewGame("3");
}

TEST_CASE("BackStats levels: every windowed report opens with its header and the drain writes nothing", "[back-stats]") {
    UseSelection("1,storage,mesh");
    BeginSession();
    CHECK(RunReport().empty()); // the drain
    const std::vector<std::string> first = Window();
    REQUIRE_FALSE(first.empty());
    CHECK(first[0] == "Statistics report #1: window 10.0 s; level basic; groups storage,mesh");
    const std::vector<std::string> second = Window();
    REQUIRE_FALSE(second.empty());
    CHECK(second[0] == "Statistics report #2: window 10.0 s; level basic; groups storage,mesh");
    CHECK(captured_functions.front() == "Report");
    // A new game numbers its reports from 1 again.
    NewGame("full");
    const std::vector<std::string> next = Window();
    REQUIRE_FALSE(next.empty());
    CHECK(next[0] == "Statistics report #1: window 10.0 s; level full; groups none");
}

TEST_CASE("BackStats levels: BeginSession announces the selection and logs an error for a part not recognised",
          "[back-stats]") {
    const auto begin = [](const char* value) {
        UseSelection(value);
        captured_lines.clear();
        captured_functions.clear();
        captured_levels.clear();
        BeginSession();
    };
    begin("2,storage,verify,uplod,off");
    REQUIRE(captured_lines.size() == 2);
    CHECK(captured_lines[0] ==
          "Statistics on: EDEN_BACK_THREAD_STATS=2,storage,verify,uplod,off; level medium; groups storage; verify on");
    CHECK(captured_levels[0] == Common::Log::Level::Info);
    CHECK(captured_functions[0] == "BeginSession");
    CHECK(captured_levels[1] == Common::Log::Level::Error);
    CHECK(Contains(captured_lines[1], "parts not recognised, ignored: 'uplod', 'off'"));
    CHECK(Contains(captured_lines[1], "valid parts: " + BackStatsSelection::ValidParts()));
    begin("1");
    REQUIRE(captured_lines.size() == 1);
    CHECK(captured_lines[0] == "Statistics on: EDEN_BACK_THREAD_STATS=1; level basic; groups none; verify off");
    begin("0");
    CHECK(captured_lines.empty()); // statistics off: nothing to announce
}

TEST_CASE("BackStats levels: a basic report written as a log gives tools/perf-report its figures", "[back-stats]") {
    NewGame("1");
    // Five reports of 50000 draws/s, written as the emulator writes them (time, class, file and function, text).
    std::string log;
    for (int n = 1; n <= 5; ++n) {
        draw_thread.draws += 500000;
        draw_thread.back_loop = true;
        draw_thread.back_busy += 15'000'000'000ULL;
        for (const std::string& line : Window()) {
            log += fmt::format("[{:12.6f}] Render.Vulkan <Info> video_core\\back_thread_stats.cpp:1:Report: {}\n",
                               4.0 * n, line);
        }
    }
    CHECK(Contains(log, "level basic"));
    CHECK_FALSE(Contains(log, "Sample segments"));
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / fmt::format("back-stats-e2e-{}.txt", static_cast<long>(getpid()));
    {
        std::ofstream file(path);
        file << log;
    }
    const std::string command = fmt::format("python3 -I {}/tools/perf-report/perf_report.py {} --from 0 --to 100 2>&1",
                                            BACK_STATS_ROOT, path.string());
    std::string output;
    if (FILE* pipe = popen(command.c_str(), "r")) {
        std::array<char, 4096> buffer{};
        while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
            output += buffer.data();
        }
        CHECK(pclose(pipe) == 0);
    }
    std::filesystem::remove(path);
    INFO(output);
    CHECK(Contains(output, "window 0..100 s of the log (given by --from/--to; frames, p95 and tail use this interval), 5 reports"));
    // 50000 draws/s over a window of ten seconds and the few microseconds the test itself takes.
    CHECK(std::regex_search(output, std::regex{R"(back thread: busy [0-9.]+%, (49[0-9]{3}|50000) draws/s on E \(lent\), )"}));
    // The figures of the basic lines, with a value (not "not in this log").
    for (const char* figure : {"Vulkan worker busy: [0-9.]+%", "front waiting for guest submissions: [0-9.]+% of a second",
                               "front waiting on the back \\(split drains\\): [0-9.]+% of a second",
                               "other threads in Wait\\(tick\\): [0-9.]+% of a second"}) {
        INFO(figure);
        CHECK(std::regex_search(output, std::regex{figure}));
    }
    // 3.38: the spans and the cache locks are of the medium level (the front's drain waits are on Split handoffs, 3.39).
    for (const char* figure : {"PrepareCounter (occlusion segments): not in this log (level basic",
                               "query prepare span: not in this log (level basic",
                               "guest threads waiting for the cache locks (OnCPUWrite, all threads): not in this log (level basic"}) {
        INFO(figure);
        CHECK(Contains(output, figure));
    }
}

TEST_CASE("BackStats levels: the basic GPU-written list line says the cost path counters and takes them (15.48, 15.51)",
          "[back-stats]") {
    // docs/gpu-produced-data-plan.md 15.48 item 1 and 15.51 (a) to (c): each counter in its place, at the basic level,
    // the drain time in us/s as the apply time beside it, and nothing left for the next window.
    NewGame("1");
    auto& lists = shared.gpu_lists;
    Add(lists.in_method, 40);
    Add(lists.in_macro, 30);
    Add(lists.in_inline, 10);
    Add(lists.downloaded, 20);
    Add(lists.downloaded_bytes, 640);
    Add(lists.drain_pending, 50);
    Add(lists.list_page_writes, 70);
    Add(lists.apply_ticks, 9'000'000);
    Add(lists.drain_ticks, 9'000'000);
    const std::string line = Find(Window(), "GPU-written command lists (15.13):");
    REQUIRE_FALSE(line.empty());
    CHECK(Contains(line, "positive entries starting inside a method's data 4/s (3D macro 3/s, compute inline 1/s;"));
    CHECK(Contains(line, "those whose download found GPU-modified bytes 2/s (64 B/s)"));
    CHECK(Contains(line, "those whose drain found the back with work 5/s"));
    CHECK(Contains(line, "GPU writes over known list pages 7/s"));
    // The same ticks give the same microseconds per second in both places.
    const std::regex apply_re{"15\\.42: ([0-9]+) us/s"};
    const std::regex drain_re{"drain time ([0-9]+) us/s"};
    std::smatch apply;
    std::smatch drain;
    REQUIRE(std::regex_search(line, apply, apply_re));
    REQUIRE(std::regex_search(line, drain, drain_re));
    CHECK(apply[1] != "0");
    CHECK(drain[1] == apply[1]);
    const std::string next = Find(Window(), "GPU-written command lists (15.13):");
    CHECK(Contains(next, "positive entries starting inside a method's data 0/s (3D macro 0/s, compute inline 0/s;"));
    CHECK(Contains(next, "those whose download found GPU-modified bytes 0/s (0 B/s)"));
    CHECK(Contains(next, "those whose drain found the back with work 0/s, drain time 0 us/s"));
    CHECK(Contains(next, "GPU writes over known list pages 0/s"));
}

TEST_CASE("BackStats levels: the basic video memory line says the device, the cache and the images of the window",
          "[back-stats]") {
    // The line of every measured run: the device's usage and budget read once through the source the rasterizer passes,
    // the cache's accounting as it last stored it, and the image counters of the window, shared with the View resolution
    // (P8) line (taken once: a second window starts at zero, and the P8 line says the same numbers).
    NewGame("1");
    struct Device {
        u64 used, budget;
        int reads{};
    } device{6144ULL << 20, 15360ULL << 20};
    report_query = [](void* context, u64& used, u64& budget) {
        auto& d = *static_cast<Device*>(context);
        ++d.reads;
        used = d.used;
        budget = d.budget;
        return true;
    };
    report_context = &device;
    shared.image_memory_used.store(5000ULL << 20, std::memory_order_relaxed);
    shared.image_memory_expected.store(4000ULL << 20, std::memory_order_relaxed);
    shared.image_memory_critical.store(6000ULL << 20, std::memory_order_relaxed);
    Add(shared.images_created, 300);
    Add(shared.images_deleted, 200);
    Add(shared.images_deleted_by[1], 50);
    Add(shared.images_deleted_by[2], 30);
    Add(shared.images_deleted_by[3], 10);
    Add(shared.images_deleted_by[4], 60);
    Add(shared.images_deleted_by[8], 40);
    Add(shared.superseded_deleted_bytes, 105ULL << 20);
    const std::vector<std::string> lines = Window();
    const std::string line = Find(lines, "Video memory:");
    REQUIRE_FALSE(line.empty());
    CHECK(line == "Video memory: device used 6144 of 15360 MiB; texture cache 5000 MiB (collector expected 4000, critical "
                  "6000 MiB); images created 30/s, deleted 20/s (by the collector 9/s, by the superseded target sweep "
                  "4/s, 10.5 MiB/s)");
    CHECK(device.reads == 1);
    // Level basic prints no P8 line; its numbers are the same counters, so the next window starts empty.
    CHECK(Find(lines, "View resolution (P8):").empty());
    report_query = nullptr;
    report_context = nullptr;
    const std::string next = Find(Window(), "Video memory:");
    CHECK(Contains(next, "device not available;"));
    CHECK(Contains(next, "images created 0/s, deleted 0/s (by the collector 0/s, by the superseded target sweep 0/s, "
                         "0.0 MiB/s)"));
    // At full level the P8 line carries the same images, from the same counters.
    NewGame("full");
    Add(shared.images_created, 300);
    Add(shared.images_deleted, 200);
    Add(shared.images_deleted_by[1], 50);
    const std::vector<std::string> full = Window();
    CHECK(Contains(Find(full, "View resolution (P8):"), "Images created 30/s, deleted 20/s."));
    CHECK(Contains(Find(full, "Video memory:"), "images created 30/s, deleted 20/s (by the collector 5/s, by the "
                                                "superseded target sweep 0/s, 0.0 MiB/s)"));
    shared.image_memory_used.store(0, std::memory_order_relaxed);
    shared.image_memory_expected.store(0, std::memory_order_relaxed);
    shared.image_memory_critical.store(0, std::memory_order_relaxed);
}

TEST_CASE("BackStats levels: the P8 line says the superseded target sweep and takes its counters (7.10.37)",
          "[back-stats]") {
    // The sweep's deletions and bytes are shared with the Video memory line; the kept reasons and the refusal are P8's
    // own; the gauge is stored by the sweep at the end of a pass and printed as it is.
    NewGame("full");
    Add(shared.images_deleted, 30);
    Add(shared.images_deleted_by[8], 30);
    Add(shared.superseded_deleted_bytes, 30ULL << 20);
    for (u64 reason = 0; reason < 8; ++reason) {
        Add(shared.superseded_kept[reason], 10 * (reason + 1));
    }
    shared.superseded_alive.store(7, std::memory_order_relaxed);
    shared.superseded_alive_bytes.store(96ULL << 20, std::memory_order_relaxed);
    const std::vector<std::string> lines = Window();
    const std::string view = Find(lines, "View resolution (P8):");
    REQUIRE_FALSE(view.empty());
    CHECK(Contains(view, "(14) superseded render targets (7.10.37): deleted without download by the sweep 3/s, 3.0 "
                         "MiB/s; looked at and kept: not GPU-only 2/s, shape 3/s, read by the CPU 4/s, used in the last "
                         "60 frames 5/s, bound 6/s, download queued 7/s, not covered by a newer image 8/s, refused "
                         "because the record of ranges is full 1/s; superseded images alive at the last full pass 7 "
                         "(96 MiB)"));
    CHECK(Contains(Find(lines, "Video memory:"), "by the superseded target sweep 3/s, 3.0 MiB/s)"));
    const std::string next = Find(Window(), "View resolution (P8):");
    CHECK(Contains(next, "deleted without download by the sweep 0/s, 0.0 MiB/s; looked at and kept: not GPU-only 0/s, "
                         "shape 0/s, read by the CPU 0/s, used in the last 60 frames 0/s, bound 0/s, download queued "
                         "0/s, not covered by a newer image 0/s, refused because the record of ranges is full 0/s; "
                         "superseded images alive at the last full pass 7 (96 MiB)"));
    shared.superseded_alive.store(0, std::memory_order_relaxed);
    shared.superseded_alive_bytes.store(0, std::memory_order_relaxed);
}

TEST_CASE("BackStats levels: the basic GPU-written list line says the one-read-per-cut counters and takes them (15.59)",
          "[back-stats]") {
    // docs/gpu-produced-data-plan.md 15.59 (LW-1): each counter in its place, the snapshots taken as the sum of the four
    // reasons, and nothing left for the next window.
    NewGame("1");
    auto& lists = shared.gpu_lists;
    Add(lists.snapshot_entries, 900);
    Add(lists.snapshots_first, 10);
    Add(lists.snapshots_epoch, 20);
    Add(lists.snapshots_outside, 30);
    Add(lists.snapshots_cpu, 40);
    Add(lists.snapshot_bytes, 5000);
    Add(lists.snapshot_missed, 60);
    Add(lists.verify_compared, 70);
    Add(lists.verify_different, 80);
    const std::string line = Find(Window(), "GPU-written command lists (15.13):");
    REQUIRE_FALSE(line.empty());
    CHECK(Contains(line, "entries composed from the snapshot 90/s, snapshots taken 10/s (first 1/s, new cut 2/s, page "
                         "outside 3/s, CPU writes over GPU words 4/s), bytes copied into snapshots 500 B/s, snapshot "
                         "reads outside its ranges (an error) 6/s; verify: entries compared 7/s, with different bytes "
                         "8/s"));
    const std::string next = Find(Window(), "GPU-written command lists (15.13):");
    CHECK(Contains(next, "entries composed from the snapshot 0/s, snapshots taken 0/s (first 0/s, new cut 0/s, page "
                         "outside 0/s, CPU writes over GPU words 0/s), bytes copied into snapshots 0 B/s, snapshot "
                         "reads outside its ranges (an error) 0/s; verify: entries compared 0/s, with different bytes "
                         "0/s"));
}

TEST_CASE("BackStats levels: the basic GPU-written list line says the producer copies and takes them (LW-2, 32.42)",
          "[back-stats]") {
    // docs/draw-path-plan.md 32.42 (LW2-D1, D4, D5): each counter in its place, the stale fallbacks as the sum of the
    // kinds and by kind, the wait in microseconds, nothing left for the next window.
    NewGame("1");
    auto& lists = shared.gpu_lists;
    Add(lists.copy_flushes, 10);
    Add(lists.copy_pages, 30);
    Add(lists.copy_skipped_unordered, 20);
    Add(lists.copy_hits, 500);
    Add(lists.copy_hits_after_cpu, 60);
    Add(lists.copy_fallbacks_new, 20);
    Add(lists.copy_fallbacks_incomplete, 40);
    for (size_t kind = 1; kind < 7; ++kind) {
        Add(lists.copy_fallbacks_stale[kind], 10 * kind);
    }
    Add(lists.copy_fallbacks_tick, 90);
    const std::string line = Find(Window(), "GPU-written command lists (15.13):");
    REQUIRE_FALSE(line.empty());
    CHECK(Contains(line, "producer copies (LW-2, draw-path-plan 32.42): producers that copied 1/s (3 pages/s), "
                         "skipped inside a posted packet or a draw scope (must be 0) 2/s, snapshot pages read from a copy 50/s (after CPU writes 6/s), downloaded instead: no copy 2/s, copy short of the GPU "
                         "words 4/s, changed since the producer 21/s (draw 1/s, inline 2/s, clear 3/s, upload 4/s, CPU "
                         "5/s, delete 6/s), tick not submitted (an error) 9/s; waits for copy ticks with the cache's "
                         "lock held "));
    const std::string next = Find(Window(), "GPU-written command lists (15.13):");
    CHECK(Contains(next, "producers that copied 0/s (0 pages/s), skipped inside a posted packet or a draw scope (must "
                         "be 0) 0/s, snapshot pages read from a copy 0/s (after CPU writes 0/s), downloaded "
                         "instead: no copy 0/s, copy short of the GPU words 0/s, changed since the producer 0/s (draw "
                         "0/s, inline 0/s, clear 0/s, upload 0/s, CPU 0/s, delete 0/s), tick not submitted (an error) "
                         "0/s; waits for copy ticks with the cache's lock held 0 us/s"));
}

TEST_CASE("BackStats levels: the basic GPU-written list line says the handle table copies and takes them (HT1, 10.144)",
          "[back-stats]") {
    // docs/critical-path-study.md 10.144 (HT1): pages registered is a gauge (it stays), the others per second and taken;
    // the five verdicts of the lent draws' tables in the order of HandleTableCopies::Verdict.
    NewGame("1");
    auto& lists = shared.gpu_lists;
    lists.ht_pages.store(12, std::memory_order_relaxed);
    Add(lists.ht_refused, 30);
    Add(lists.ht_noted, 60);
    Add(lists.ht_copies, 40);
    Add(lists.ht_copy_bytes, 500);
    Add(lists.ht_producer_no_copy, 50);
    for (size_t verdict = 0; verdict < lists.ht_checks.size(); ++verdict) {
        Add(lists.ht_checks[verdict], 10 * (verdict + 1));
    }
    const std::string line = Find(Window(), "GPU-written command lists (15.13):");
    REQUIRE_FALSE(line.empty());
    CHECK(Contains(line, "handle table copies (HT1, critical-path-study 10.144, read only by handle_table_read=verify): "
                         "pages registered 12, refused at the limit 3/s, pages noted by writes 6/s, copies 4/s (50 B/s), "
                         "producer pages left "
                         "without a copy 5/s; "
                         "the tables of lent draws found: current 1/s, covered in part 2/s, not registered 3/s, "
                         "registered with no copy 4/s, changed since the copy 5/s"));
    const std::string next = Find(Window(), "GPU-written command lists (15.13):");
    CHECK(Contains(next, "pages registered 12, refused at the limit 0/s, pages noted by writes 0/s, copies 0/s (0 B/s), "
                         "producer pages left "
                         "without a copy 0/s; the tables of lent draws found: current 0/s, covered in part 0/s, not "
                         "registered 0/s, registered with no copy 0/s, changed since the copy 0/s"));
}

TEST_CASE("BackStats levels: the auto fragment of the GPU-written list line says the decider's gauges in the report's "
          "microseconds and takes its counters (15.65)",
          "[back-stats]") {
    // docs/gpu-produced-data-plan.md 15.65 (LW-1c): n_hat and b as they are, S, E and C converted with the window's ticks
    // per microsecond (the conversion of every tick counter of the report, also what TicksPerMicrosecond gives the log),
    // the epoch counters per second and taken; the gauges stay (last writer) and a new game clears them.
    NewGame("1");
    auto& lists = shared.gpu_lists;
    // The window of Age() is 10 s over 30e9 ticks: about 3000 ticks per microsecond.
    StoreAutoGauges(3.5, 3000.0 * 540.0, 3000.0 * 80.0, 3000.0 * 1.0, 540.0 / 79.0);
    Add(lists.auto_bought_first, 10);
    Add(lists.auto_bought_mid, 20);
    Add(lists.auto_rented_only, 6000);
    Add(lists.auto_refreshes, 30);
    Add(lists.auto_retakes, 40);
    const std::string line = Find(Window(), "GPU-written command lists (15.13):");
    REQUIRE_FALSE(line.empty());
    const double ticks_per_us = TicksPerMicrosecond();
    CHECK(ticks_per_us == Catch::Approx(3000.0).epsilon(0.01));
    const std::regex fragment_re{"auto \\(15\\.65\\): n_hat 3\\.5 entries per cut, S ([0-9.]+) us, E ([0-9.]+) us, C "
                                 "([0-9.]+) us, b 6\\.8; cuts bought at the first entry 1/s, bought mid-cut 2/s, rented "
                                 "only 600/s, refreshes 3/s, retakes 4/s"};
    std::smatch fragment;
    REQUIRE(std::regex_search(line, fragment, fragment_re));
    // The same conversion: the printed microseconds are the ticks over the report's own rate, to the printed digit.
    CHECK(std::stod(fragment[1]) == Catch::Approx(3000.0 * 540.0 / ticks_per_us).margin(0.006));
    CHECK(std::stod(fragment[2]) == Catch::Approx(3000.0 * 80.0 / ticks_per_us).margin(0.006));
    CHECK(std::stod(fragment[3]) == Catch::Approx(3000.0 / ticks_per_us).margin(0.006));
    CHECK(std::stod(fragment[1]) == Catch::Approx(540.0).epsilon(0.01));
    const std::string next = Find(Window(), "GPU-written command lists (15.13):");
    CHECK(Contains(next, "auto (15.65): n_hat 3.5 entries per cut,"));
    CHECK(Contains(next, "cuts bought at the first entry 0/s, bought mid-cut 0/s, rented only 0/s, refreshes 0/s, "
                         "retakes 0/s"));
    NewGame("1");
    CHECK(Contains(Find(Window(), "GPU-written command lists (15.13):"),
                   "auto (15.65): n_hat 0.0 entries per cut, S 0.00 us, E 0.00 us, C 0.00 us, b 0.0;"));
}

namespace {
/// BackStats::mode is a const read from the environment when the process starts, and the lock timers only stamp while it
/// is not 0. A case that needs them on runs itself again, by its tag, in a child whose variable says so, and the parent
/// checks that the child passed (its output is shown when it did not). Returns true in the parent (nothing more to do).
bool RunWithStatsOn(const char* tag = "[lock-by-core]") {
    if (mode != 0) {
        return false;
    }
    const std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe");
    const std::filesystem::path log = std::filesystem::temp_directory_path() / fmt::format("bsh-child-{}.log", getpid());
    const int status = std::system(
        fmt::format("EDEN_BACK_THREAD_STATS=3 '{}' '{}' > '{}' 2>&1", exe.string(), tag, log.string()).c_str());
    std::ifstream in{log};
    const std::string output{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    std::filesystem::remove(log);
    INFO(output);
    CHECK(status == 0);
    CHECK(Contains(output, "All tests passed"));
    return true;
}
} // namespace

TEST_CASE("BackStats levels: the cache lock waits by guest core count by bucket and core, and only with their line "
          "(draw-path-plan 11.1)",
          "[back-stats][lock-by-core]") {
    if (RunWithStatsOn()) {
        return;
    }
    const auto row = [](size_t core, size_t bucket) -> LockCounters& { return shared.core_locks[core][bucket]; };
    const auto timed = [](LockCounters& bucket) {
        const LockTimer timer{bucket};
        timer.Acquired();
    };
    const auto total = [&]() {
        u64 sum = 0;
        for (const auto& per_core : shared.core_locks) {
            for (const LockCounters& bucket : per_core) {
                sum += bucket.count.load();
            }
        }
        return sum;
    };
    NewGame("3");
    // Each lock of the two buckets lands on the row of the core the thread noted, and the bucket it already counted.
    NoteGuestCore(2);
    timed(shared.cpu_write);
    CHECK(row(2, 0).count.load() == 1);
    CHECK(row(2, 0).ticks.load() == shared.cpu_write.ticks.load()); // the same ticks as the bucket of the line above
    timed(shared.other_locks);
    timed(shared.other_locks);
    CHECK(row(2, 1).count.load() == 2);
    CHECK(row(2, 1).ticks.load() == shared.other_locks.ticks.load());
    CHECK(row(2, 0).count.load() == 1);
    // Another core, and a thread id that is not a guest core (the last row).
    NoteGuestCore(0);
    timed(shared.cpu_write);
    CHECK(row(0, 0).count.load() == 1);
    NoteGuestCore(Core::Hardware::NUM_CPU_CORES + 9);
    timed(shared.other_locks);
    CHECK(row(Core::Hardware::NUM_CPU_CORES, 1).count.load() == 1);
    // The other buckets and the draw thread have no row; the totals of the existing line still count them.
    const u64 before = total();
    timed(shared.cached_writes);
    is_draw_thread = true;
    timed(shared.cpu_write);
    is_draw_thread = false;
    CHECK(total() == before);
    CHECK(shared.cached_writes.count.load() == 1);
    CHECK(shared.draw_thread_locks.count.load() == 1);
    // A thread that never noted a core is not a guest core.
    std::thread{[&]() { timed(shared.cpu_write); }}.join();
    CHECK(row(Core::Hardware::NUM_CPU_CORES, 0).count.load() == 1);
    // Without the line (levels 1 and 2, or off) the note and the accounting by core do not run; the bucket of the
    // "Cache locks" line counts from the medium level only (3.38), at level 1 the timer does not run at all.
    for (const auto& [value, bucket_counts] : std::array<std::pair<const char*, bool>, 4>{
             {{"1", false}, {"2", true}, {"1,descriptors", false}, {"0", false}}}) {
        INFO(value);
        UseSelection(value);
        guest_core = Core::Hardware::NUM_CPU_CORES;
        NoteGuestCore(1);
        CHECK(guest_core == Core::Hardware::NUM_CPU_CORES);
        guest_core = 1;
        const u64 sum = total();
        const u64 bucket = shared.cpu_write.count.load();
        timed(shared.cpu_write);
        CHECK(total() == sum);
        CHECK(shared.cpu_write.count.load() == bucket + (bucket_counts ? 1 : 0));
    }
    // With the group alone at level 1 the line by core prints, so its accounting runs; the medium bucket does not.
    UseSelection("1,held");
    guest_core = 4;
    const u64 other_before = shared.other_locks.count.load();
    timed(shared.other_locks);
    CHECK(row(4, 1).count.load() == 1);
    CHECK(shared.other_locks.count.load() == other_before);
    NewGame("3"); // drains
    guest_core = Core::Hardware::NUM_CPU_CORES;
}

TEST_CASE("BackStats levels: the lock waits by guest core line prints per second figures in the order of the cores "
          "(draw-path-plan 11.1)",
          "[back-stats][lock-by-core]") {
    if (RunWithStatsOn()) {
        return;
    }
    NewGame("3");
    // One window of ten seconds: counts /10, ticks over ticks_per_us (3000 after Age) and the seconds.
    shared.core_locks[2][0].count.store(30);
    shared.core_locks[2][0].ticks.store(30'000'000);
    shared.core_locks[2][1].count.store(70);
    shared.core_locks[2][1].ticks.store(60'000'000);
    shared.core_locks[Core::Hardware::NUM_CPU_CORES][0].count.store(110);
    shared.core_locks[Core::Hardware::NUM_CPU_CORES][0].ticks.store(15'000'000);
    shared.core_locks[Core::Hardware::NUM_CPU_CORES][1].count.store(130);
    shared.core_locks[Core::Hardware::NUM_CPU_CORES][1].ticks.store(90'000'000);
    const std::vector<std::string> lines = Window();
    const std::string line = Find(lines, "Lock waits by guest core (11.1;");
    REQUIRE_FALSE(line.empty());
    // One line, right after "Cache locks:", with a cell for every core and then the threads that are not cores.
    size_t position = 0;
    while (position < lines.size() && lines[position].rfind("Cache locks:", 0) != 0) {
        ++position;
    }
    REQUIRE(position + 1 < lines.size());
    CHECK(lines[position + 1] == line);
    CHECK(line.find('\n') == std::string::npos);
    const std::regex cell_re{"(core [0-9]+|other threads) ([0-9]+)/s ([0-9]+) us/s \\| ([0-9]+)/s ([0-9]+) us/s"};
    std::vector<std::array<std::string, 5>> cells;
    for (std::sregex_iterator it{line.begin(), line.end(), cell_re}, end; it != end; ++it) {
        cells.push_back({(*it)[1], (*it)[2], (*it)[3], (*it)[4], (*it)[5]});
    }
    REQUIRE(cells.size() == Core::Hardware::NUM_CPU_CORES + 1);
    for (size_t core = 0; core < Core::Hardware::NUM_CPU_CORES; ++core) {
        CHECK(cells[core][0] == fmt::format("core {}", core));
        if (core != 2) {
            CHECK(cells[core] == std::array<std::string, 5>{cells[core][0], "0", "0", "0", "0"});
        }
    }
    const auto close_to = [](const std::string& text, int expected) { return std::abs(std::stoi(text) - expected) <= 20; };
    CHECK(cells[2][1] == "3");
    CHECK(close_to(cells[2][2], 1000));
    CHECK(cells[2][3] == "7");
    CHECK(close_to(cells[2][4], 2000));
    const auto& rest = cells[Core::Hardware::NUM_CPU_CORES];
    CHECK(rest[0] == "other threads");
    CHECK(rest[1] == "11");
    CHECK(close_to(rest[2], 500));
    CHECK(rest[3] == "13");
    CHECK(close_to(rest[4], 3000));
    // Out of the level the line is not printed and its counters are not taken (3.38: nothing counts them there).
    NewGame("1");
    shared.core_locks[1][0].count.store(5);
    const std::vector<std::string> basic = Window();
    CHECK_FALSE(Has(basic, "Lock waits by guest core"));
    CHECK(shared.core_locks[1][0].count.load() == 5);
    NewGame("3");
    CHECK(shared.core_locks[1][0].count.load() == 0); // the drain
}

TEST_CASE("BackStats levels: the guest callbacks line prints per second figures by core, at the medium level, and takes its "
          "counters (draw-path-plan 19.1)",
          "[back-stats][guest-callbacks]") {
    namespace G = GuestCallbacks;
    constexpr size_t Cores = Core::Hardware::NUM_CPU_CORES;
    constexpr auto at = [](G::Kind kind) { return static_cast<size_t>(kind); };
    // The counters: a row per core and one for the threads that are not a core (anything at or above Cores lands on it).
    G::Counters<Cores> counters;
    counters.Add(0, G::Kind::CounterRead);
    counters.Add(0, G::Kind::CounterRead, 4);
    counters.Add(3, G::Kind::SlowRead, 7);
    counters.Add(3, G::Kind::CachedRead, 2);
    counters.Add(3, G::Kind::GpuModified);
    counters.Add(5, G::Kind::SlowWrite, 9);
    counters.Add(5, G::Kind::Svc, 11);
    counters.Add(Cores, G::Kind::Svc, 13);
    counters.Add(Cores + 40, G::Kind::SlowWrite, 17);
    const auto taken = G::Take(counters);
    CHECK(taken.rows[0][at(G::Kind::CounterRead)] == 5);
    CHECK(taken.rows[3][at(G::Kind::SlowRead)] == 7);
    CHECK(taken.rows[3][at(G::Kind::CachedRead)] == 2);
    CHECK(taken.rows[3][at(G::Kind::GpuModified)] == 1);
    CHECK(taken.rows[5][at(G::Kind::SlowWrite)] == 9);
    CHECK(taken.rows[5][at(G::Kind::Svc)] == 11);
    CHECK(taken.rows[Cores][at(G::Kind::Svc)] == 13);
    CHECK(taken.rows[Cores][at(G::Kind::SlowWrite)] == 17);
    CHECK(taken.rows[0][at(G::Kind::SlowRead)] == 0);
    for (const auto& row : G::Take(counters).rows) { // the take emptied them
        for (const u64 value : row) {
            CHECK(value == 0);
        }
    }
    // The text, exactly: seconds divide, zero cells say 0, the order is core 0..5 and then the threads that are not a core.
    G::Totals<Cores> totals;
    totals.rows[0] = {2'000'000, 300'000, 200'000, 5'000, 40'000, 100};
    totals.rows[Cores] = {0, 0, 0, 0, 0, 20};
    CHECK(G::Format(totals, 10.0) ==
          "Guest callbacks by core (draw-path-plan 19): core 0: counter reads 200000/s, slow reads 30000/s (cached pages "
          "20000/s, of them GPU-modified 500/s), slow writes 4000/s, SVCs 10/s; core 1: counter reads 0/s, slow reads 0/s "
          "(cached pages 0/s, of them GPU-modified 0/s), slow writes 0/s, SVCs 0/s; core 2: counter reads 0/s, slow reads "
          "0/s (cached pages 0/s, of them GPU-modified 0/s), slow writes 0/s, SVCs 0/s; core 3: counter reads 0/s, slow "
          "reads 0/s (cached pages 0/s, of them GPU-modified 0/s), slow writes 0/s, SVCs 0/s; core 4: counter reads 0/s, "
          "slow reads 0/s (cached pages 0/s, of them GPU-modified 0/s), slow writes 0/s, SVCs 0/s; core 5: counter reads "
          "0/s, slow reads 0/s (cached pages 0/s, of them GPU-modified 0/s), slow writes 0/s, SVCs 0/s; other threads: "
          "counter reads 0/s, slow reads 0/s (cached pages 0/s, of them GPU-modified 0/s), slow writes 0/s, SVCs 2/s");
    CHECK(G::Format(totals, 0.0).find("counter reads 0/s") != std::string::npos); // no division by an empty window
    // In the report: one line at the medium level (3.38), after the lines of 11.3, with the cells of the window taken.
    NewGame("3");
    G::Take(shared.guest_callbacks);
    shared.guest_callbacks.rows[1].cell[at(G::Kind::CounterRead)].store(5'000'000);
    shared.guest_callbacks.rows[1].cell[at(G::Kind::SlowRead)].store(800'000);
    shared.guest_callbacks.rows[1].cell[at(G::Kind::CachedRead)].store(600'000);
    shared.guest_callbacks.rows[1].cell[at(G::Kind::GpuModified)].store(1'000);
    shared.guest_callbacks.rows[1].cell[at(G::Kind::SlowWrite)].store(30'000);
    shared.guest_callbacks.rows[1].cell[at(G::Kind::Svc)].store(70'000);
    shared.guest_callbacks.rows[Cores].cell[at(G::Kind::Svc)].store(500);
    std::vector<std::string> lines = Window();
    const std::string line = Find(lines, "Guest callbacks by core (draw-path-plan 19):");
    REQUIRE_FALSE(line.empty());
    CHECK(line.find('\n') == std::string::npos);
    size_t position = 0;
    while (position < lines.size() && lines[position].rfind("Held write answers (11.3;", 0) != 0) {
        ++position;
    }
    REQUIRE(position + 1 < lines.size());
    CHECK(lines[position + 1] == line);
    const std::regex core1{"core 1: counter reads ([0-9]+)/s, slow reads ([0-9]+)/s \\(cached pages ([0-9]+)/s, of them "
                           "GPU-modified ([0-9]+)/s\\), slow writes ([0-9]+)/s, SVCs ([0-9]+)/s; core 2:"};
    std::smatch cells;
    REQUIRE(std::regex_search(line, cells, core1));
    // Ten seconds (the case ages the clock) and a few milliseconds of the run: within 1%.
    const auto near = [](const std::string& text, double expected) { return std::abs(std::stod(text) - expected) <= expected * 0.01 + 1; };
    CHECK(near(cells[1], 500'000));
    CHECK(near(cells[2], 80'000));
    CHECK(near(cells[3], 60'000));
    CHECK(near(cells[4], 100));
    CHECK(near(cells[5], 3'000));
    CHECK(near(cells[6], 7'000));
    CHECK(line.find("core 0: counter reads 0/s, slow reads 0/s (cached pages 0/s, of them GPU-modified 0/s), slow writes "
                    "0/s, SVCs 0/s; core 1:") != std::string::npos);
    CHECK(line.rfind("other threads: counter reads 0/s, slow reads 0/s (cached pages 0/s, of them GPU-modified 0/s), slow "
                     "writes 0/s, SVCs 50/s") != std::string::npos);
    // The window took them; the line prints at the medium level and with the group perf, not at the basic level.
    NewGame("2");
    shared.guest_callbacks.rows[4].cell[at(G::Kind::SlowRead)].store(100'000);
    lines = Window();
    CHECK(Has(lines, "Guest callbacks by core (draw-path-plan 19):"));
    CHECK(shared.guest_callbacks.rows[4].cell[at(G::Kind::SlowRead)].load() == 0);
    NewGame("1,perf");
    CHECK(Has(Window(), "Guest callbacks by core (draw-path-plan 19):"));
    NewGame("1");
    CHECK_FALSE(Has(Window(), "Guest callbacks by core (draw-path-plan 19):"));
    NewGame("3");
}

TEST_CASE("BackStats levels: the guest callback notes count by core, mark the thread inside a slow read, and do nothing with "
          "statistics off (draw-path-plan 19.1)",
          "[back-stats][guest-callbacks-scope]") {
    namespace G = GuestCallbacks;
    constexpr size_t Cores = Core::Hardware::NUM_CPU_CORES;
    constexpr auto at = [](G::Kind kind) { return static_cast<size_t>(kind); };
    const auto cell = [&](size_t core, G::Kind kind) { return shared.guest_callbacks.rows[core].cell[at(kind)].load(); };
    G::Take(shared.guest_callbacks);
    guest_read_core = no_guest_read;
    if (mode == 0) {
        // Statistics off: nothing is counted, no thread is marked, and the notes made out of a scope count nothing. The
        // same at the basic level (3.38: the line is of the medium level).
        for (const char* value : {"0", "1"}) {
        INFO(value);
        UseSelection(value);
        {
            const GuestReadScope scope{2, 1};
            CHECK(guest_read_core == no_guest_read);
            NoteGuestCachedRead();
            NoteGuestGpuModifiedRead();
        }
        NoteGuestCallback(2, G::Kind::CounterRead);
        for (size_t core = 0; core <= Cores; ++core) {
            for (const G::Kind kind : {G::Kind::CounterRead, G::Kind::SlowRead, G::Kind::CachedRead, G::Kind::GpuModified,
                                       G::Kind::SlowWrite, G::Kind::Svc}) {
                CHECK(cell(core, kind) == 0);
            }
        }
        }
        UseSelection("3");
        RunWithStatsOn("[guest-callbacks-scope]");
        return;
    }
    UseSelection("2");
    // A slow read counts its reads on the core and marks the thread until the scope ends; what it causes counts there.
    {
        const GuestReadScope scope{3, 1};
        CHECK(guest_read_core == 3);
        NoteGuestCachedRead();
        NoteGuestCachedRead();
        NoteGuestGpuModifiedRead();
        {
            const GuestReadScope two{3, 2}; // a 128-bit read is two 64-bit ones
            NoteGuestCachedRead();
        }
        CHECK(guest_read_core == 3); // the inner scope gives the mark back to the outer one
    }
    CHECK(guest_read_core == no_guest_read);
    CHECK(cell(3, G::Kind::SlowRead) == 3);
    CHECK(cell(3, G::Kind::CachedRead) == 3);
    CHECK(cell(3, G::Kind::GpuModified) == 1);
    // Outside a scope (the HLE services reading guest memory) the same calls count nothing.
    NoteGuestCachedRead();
    NoteGuestGpuModifiedRead();
    CHECK(cell(3, G::Kind::CachedRead) == 3);
    CHECK(cell(3, G::Kind::GpuModified) == 1);
    // A core id that is not a guest core goes to the last row; the marks of two threads are their own.
    {
        const GuestReadScope scope{Cores + 5, 1};
        CHECK(guest_read_core == Cores);
        NoteGuestCachedRead();
    }
    CHECK(cell(Cores, G::Kind::SlowRead) == 1);
    CHECK(cell(Cores, G::Kind::CachedRead) == 1);
    std::thread{[&]() {
        CHECK(guest_read_core == no_guest_read);
        const GuestReadScope scope{1, 1};
        NoteGuestGpuModifiedRead();
    }}.join();
    CHECK(cell(1, G::Kind::GpuModified) == 1);
    CHECK(guest_read_core == no_guest_read);
    NoteGuestCallback(0, G::Kind::CounterRead);
    NoteGuestCallback(0, G::Kind::SlowWrite, 2);
    NoteGuestCallback(5, G::Kind::Svc);
    CHECK(cell(0, G::Kind::CounterRead) == 1);
    CHECK(cell(0, G::Kind::SlowWrite) == 2);
    CHECK(cell(5, G::Kind::Svc) == 1);
    G::Take(shared.guest_callbacks);
}

TEST_CASE("BackStats levels: the held write answers line prints the mirror hits and the verify counts, only with its "
          "group or level (draw-path-plan 11.3)",
          "[back-stats][held-answers]") {
    NewGame("3");
    shared.held_mirror_hits.store(250'000);
    shared.held_verify_checks.store(1'000);
    shared.held_verify_disagree.store(3);
    shared.held_verify_disagree_total.store(7);
    std::vector<std::string> lines = Window();
    std::string line = Find(lines, "Held write answers (11.3;");
    REQUIRE_FALSE(line.empty());
    // Right after the lines of 11.1, 10-second window: rates are per second, the disagreements are counts.
    size_t position = 0;
    while (position < lines.size() && lines[position].rfind("Lock waits by guest core (11.1;", 0) != 0) {
        ++position;
    }
    REQUIRE(position + 1 < lines.size());
    CHECK(lines[position + 1] == line);
    // The window is about ten seconds (the clock of the case ages it): the rates are the counts over it, within 1%.
    std::smatch rates;
    REQUIRE(std::regex_search(line, rates, std::regex{"held by the mirror without the lock ([0-9]+)/s; verify: ([0-9]+) checks/s"}));
    CHECK(std::abs(std::stoi(rates[1]) - 25000) <= 250);
    CHECK(std::abs(std::stoi(rates[2]) - 100) <= 1);
    CHECK(Contains(line, "under the lock, 3 disagreements in this window, 7 in the process"));
    // The window took the window counters; the process total stays.
    CHECK(shared.held_mirror_hits.load() == 0);
    CHECK(shared.held_verify_checks.load() == 0);
    CHECK(shared.held_verify_disagree.load() == 0);
    CHECK(shared.held_verify_disagree_total.load() == 7);
    lines = Window();
    line = Find(lines, "Held write answers (11.3;");
    CHECK(Contains(line, "mirror without the lock 0/s"));
    CHECK(Contains(line, "0 checks/s under the lock, 0 disagreements in this window, 7 in the process"));
    // Outside the selection the line is not printed (levels 1 and 2), and the counters are taken all the same.
    for (const char* value : {"1", "2"}) {
        INFO(value);
        NewGame(value);
        shared.held_mirror_hits.store(10);
        CHECK_FALSE(Has(Window(), "Held write answers"));
        CHECK(shared.held_mirror_hits.load() == 0);
    }
    NewGame("1,held");
    CHECK(Has(Window(), "Held write answers (11.3;"));
    NewGame("3");
    shared.held_verify_disagree_total.store(0);
}

TEST_CASE("BackStats levels: the macro memory read simulation line follows the front macro writes, only with its group or "
          "level (draw-path-plan 14.1)",
          "[back-stats][macro-reads]") {
    NewGame("3");
    namespace R = MacroReadSim;
    shared.macro_reads.reads.store(1'000);
    shared.macro_reads.words.store(2'500);
    shared.macro_reads.reasons[static_cast<size_t>(R::Reason::NoSnapshot)].store(10);
    shared.macro_reads.reasons[static_cast<size_t>(R::Reason::Hit)].store(800);
    shared.macro_reads.hit_by[2].store(300);
    shared.macro_reads.uploads.store(5'000);
    shared.macro_reads.pages.store(12);
    std::vector<std::string> lines = Window();
    std::string line = Find(lines, "Macro memory read simulation (MD-0,");
    REQUIRE_FALSE(line.empty());
    size_t position = 0;
    while (position < lines.size() && lines[position].rfind("Front macro writes, 3D engine (V10.3", 0) != 0) {
        ++position;
    }
    REQUIRE(position + 1 < lines.size());
    CHECK(lines[position + 1] == line);
    CHECK(line.find('\n') == std::string::npos);
    // The window is about ten seconds (the clock of the case ages it): rates are the counts over it, within 1%.
    std::smatch rates;
    REQUIRE(std::regex_search(line, rates, std::regex{"reads ([0-9]+)/s, ([0-9.]+) words each; pages with a snapshot ([0-9]+) "}));
    CHECK(std::abs(std::stoi(rates[1]) - 100) <= 1);
    CHECK(rates[2] == "2.5");
    CHECK(rates[3] == "12");
    CHECK(Contains(line, "no snapshot 1/s"));
    CHECK(Contains(line, "hit 80/s"));
    CHECK(Contains(line, "draw only 30/s"));
    CHECK(Contains(line, "upload words 500/s"));
    // The window took the window counters; the gauge stays.
    CHECK(shared.macro_reads.reads.load() == 0);
    CHECK(shared.macro_reads.hit_by[2].load() == 0);
    CHECK(shared.macro_reads.pages.load() == 12);
    line = Find(Window(), "Macro memory read simulation (MD-0,");
    CHECK(Contains(line, "reads 0/s, 0.0 words each; pages with a snapshot 12 "));
    // Outside the selection the line is not printed (levels 1 and 2), and its counters are not taken (3.38: the front
    // publishes them only while the line prints, Probes; set here by hand, they wait for the drain).
    for (const char* value : {"1", "2"}) {
        INFO(value);
        NewGame(value);
        shared.macro_reads.reads.store(10);
        CHECK_FALSE(Has(Window(), "Macro memory read simulation"));
        CHECK(shared.macro_reads.reads.load() == 10);
    }
    NewGame("1,engine");
    CHECK(Has(Window(), "Macro memory read simulation (MD-0,"));
    NewGame("3");
    shared.macro_reads.pages.store(0);
}

TEST_CASE("BackStats levels: the macro memory reads line of the MD mechanism prints only while a mechanism runs, only with "
          "its group or level (draw-path-plan 14.3)",
          "[back-stats][macro-md]") {
    NewGame("3");
    namespace D = MacroReadMd;
    // Policy at drain: no mechanism, the counters are at zero and nothing is printed.
    CHECK_FALSE(Has(Window(), "Macro memory reads (MD,"));
    shared.macro_md.reads.store(1'000);
    shared.macro_md.words.store(2'500);
    shared.macro_md.hits.store(600);
    shared.macro_md.forwards.store(100);
    shared.macro_md.misses[static_cast<size_t>(D::Reason::NoSnapshot)].store(10);
    shared.macro_md.misses[static_cast<size_t>(D::Reason::Written)].store(120);
    shared.macro_md.misses[static_cast<size_t>(D::Reason::GpuWrittenPage)].store(70);
    shared.macro_md.misses[static_cast<size_t>(D::Reason::GpuWrittenUnfed)].store(30);
    shared.macro_md.written_during_drain.store(40);
    shared.macro_md.uploads.store(5'000);
    shared.macro_md.pages.store(12);
    shared.macro_md.checks.store(700);
    shared.macro_md.differences.store(4);
    shared.macro_md.differences_total.store(9);
    shared.macro_md.mode.store(static_cast<std::uint8_t>(D::Mode::Verify));
    shared.macro_md.notes_by[static_cast<size_t>(D::Source::HostWaitListCut)].store(600);
    shared.macro_md.unranged_by[static_cast<size_t>(D::Source::HostWaitListCut)].store(140);
    shared.macro_md.stale_same[static_cast<size_t>(D::Source::HostWaitListCut)].store(120);
    shared.macro_md.stale_different[static_cast<size_t>(D::Source::HostWaitListCut)].store(20);
    shared.macro_md.stale_missing.store(30);
    shared.macro_md.stale_unread.store(50);
    shared.macro_md.compute_entries[static_cast<size_t>(VideoCommon::ComputeEntryClass::Class::Launch)].store(80);
    shared.macro_md.relaxed_complete.store(90);
    shared.macro_md.relaxed[static_cast<size_t>(D::Blocker::None)][static_cast<size_t>(D::PageClass::Report)][1].store(40);
    shared.macro_md.relaxed[static_cast<size_t>(D::Blocker::None)][static_cast<size_t>(D::PageClass::Report)][2].store(60);
    shared.macro_md.became_gpu_written.store(20);
    using MacroClass = D::MacroClass;
    shared.macro_md.macro_reads[static_cast<size_t>(MacroClass::Eligible)].store(300);
    shared.macro_md.macro_drained[static_cast<size_t>(MacroClass::Eligible)].store(200);
    shared.macro_md.macro_reads[static_cast<size_t>(MacroClass::NotBackWritable)].store(50);
    shared.macro_md.macro_starts[static_cast<size_t>(MacroClass::Eligible)].store(3);
    shared.macro_md.macro_starts[static_cast<size_t>(MacroClass::DataRam)].store(2);
    shared.macro_md.refused_method.store(0x2a0);
    shared.macro_md.refused_method_macros.store(4);
    std::vector<std::string> lines = Window();
    {   // The FrontRunOnBack what-if (statistics only): its own line, right after the MD what-if, its window taken with it.
        const std::string by_macro = Find(lines, "Macro memory reads by macro (FrontRunOnBack what-if, statistics only):");
        CHECK(by_macro.find('\n') == std::string::npos);
        CHECK(Contains(by_macro, "macros seen: eligible 3, no FIFO read 0, uses 0x157 0, computed method 0, data RAM 2, "
                                 "reads a register 0, not back-writable 0;"));
        CHECK(Contains(by_macro, "by class: eligible 30/20 ("));
        CHECK(Contains(by_macro, ", not back-writable 5/0 ("));
        CHECK(Contains(by_macro, "; first method that kept a macro on the front, most frequent: 0x2a0 (4 macros)"));
        size_t what_if = 0;
        while (what_if < lines.size() && lines[what_if].rfind("Macro memory reads what-if (MD,", 0) != 0) {
            ++what_if;
        }
        REQUIRE(what_if + 1 < lines.size());
        CHECK(lines[what_if + 1] == by_macro);
        CHECK(shared.macro_md.macro_reads[static_cast<size_t>(MacroClass::Eligible)].load() == 0);
        CHECK(shared.macro_md.macro_starts[static_cast<size_t>(MacroClass::Eligible)].load() == 3); // a gauge
        shared.macro_md.macro_starts[static_cast<size_t>(MacroClass::Eligible)].store(0);
        shared.macro_md.macro_starts[static_cast<size_t>(MacroClass::DataRam)].store(0);
        CHECK(shared.macro_md.refused_method_macros.load() == 4); // a gauge
        shared.macro_md.refused_method.store(0);
        shared.macro_md.refused_method_macros.store(0);
    }
    {   // The what-if (statistics only): its own line, right after the causes, its window taken with it.
        const std::string what_if = Find(lines, "Macro memory reads what-if (MD,");
        CHECK(what_if.find('\n') == std::string::npos);
        CHECK(Contains(what_if, "compute entries per s: launch 8/s, upload data 0/s,"));
        CHECK(Contains(what_if, "misses with every page snapshotted 9/s (without 0/s)"));
        CHECK(Contains(what_if, ", none 10/s;"));
        CHECK(Contains(what_if, "none: plain 0/0/0, report page 0/4/6, GPU-written page 0/0/0;"));
        CHECK(Contains(what_if, "pages that became GPU-written during the drain 2/s"));
        size_t causes = 0;
        while (causes < lines.size() && lines[causes].rfind("Macro memory reads by cause (MD,", 0) != 0) {
            ++causes;
        }
        REQUIRE(causes + 1 < lines.size());
        CHECK(lines[causes + 1] == what_if);
        CHECK(shared.macro_md.relaxed_complete.load() == 0);
        CHECK(shared.macro_md.became_gpu_written.load() == 0);
    }
    {
        const std::string causes = Find(lines, "Macro memory reads by cause (MD,");
        CHECK(causes.find('\n') == std::string::npos);
        CHECK(Contains(causes, "waits per s: puller wait for idle 0/s, 3D wait_for_idle 0/s, command list sync 60/s,"));
        CHECK(Contains(causes, "by the latest that dropped the snapshot: puller wait for idle 0/s, 3D wait_for_idle 0/s, command list sync 14/s,"));
        CHECK(Contains(causes, "command list sync 12/s same 2/s different"));
        CHECK(Contains(causes, "; no stale snapshot 3/s, stale snapshot would still drain 0/s, stale words from memory not read (the back may be writing them) 5/s"));
        CHECK(shared.macro_md.stale_unread.load() == 0);
        CHECK(shared.macro_md.stale_same[static_cast<size_t>(D::Source::HostWaitListCut)].load() == 0);
    }
    std::string line = Find(lines, "Macro memory reads (MD,");
    REQUIRE_FALSE(line.empty());
    size_t position = 0;
    while (position < lines.size() && lines[position].rfind("Macro memory read simulation (MD-0,", 0) != 0) {
        ++position;
    }
    REQUIRE(position + 1 < lines.size());
    CHECK(lines[position + 1] == line); // right after the simulation's line
    CHECK(line.find('\n') == std::string::npos);
    CHECK(Contains(line, "macro_memory_reads=verify"));
    std::smatch rates;
    REQUIRE(std::regex_search(line, rates, std::regex{"reads ([0-9]+)/s, ([0-9.]+) words each; answered without the drain: hits ([0-9]+)/s"}));
    CHECK(std::abs(std::stoi(rates[1]) - 100) <= 1);
    CHECK(rates[2] == "2.5");
    CHECK(std::abs(std::stoi(rates[3]) - 60) <= 1);
    CHECK(Contains(line, "snapshot pages 12 "));
    // MD-B1: the reasons of the GPU-written page guard, in the misses' sum, and the drains that saw a page's first write.
    CHECK(Contains(line, "drained: misses 23/s ("));
    CHECK(Contains(line, ", GPU-written page 7/s, GPU-written pages not tracked (gpu_written_lists off) 3/s)"));
    CHECK(Contains(line, "; drained reads whose pages became GPU-written during the drain 4/s;"));
    CHECK(Contains(line, "reads with different words 4 in the window and 9 in the process"));
    { // The miss reason unranged explained: the line right after, same group and level, its window taken with it.
        size_t md = 0;
        while (md < lines.size() && lines[md] != line) {
            ++md;
        }
        REQUIRE(md + 1 < lines.size());
        CHECK(lines[md + 1].rfind("Macro memory reads by cause (MD, draw-path-plan 14.3; statistics only): ", 0) == 0);
    }
    // The window took the window counters; the gauges stay.
    CHECK(shared.macro_md.reads.load() == 0);
    CHECK(shared.macro_md.differences.load() == 0);
    CHECK(shared.macro_md.pages.load() == 12);
    CHECK(shared.macro_md.differences_total.load() == 9);
    line = Find(Window(), "Macro memory reads (MD,");
    CHECK(Contains(line, "reads 0/s, 0.0 words each"));
    CHECK(Contains(line, "9 in the process"));
    // Outside the selection the line is not printed (levels 1 and 2), and the counters are taken all the same.
    for (const char* value : {"1", "2"}) {
        INFO(value);
        NewGame(value);
        shared.macro_md.reads.store(10);
        shared.macro_md.mode.store(static_cast<std::uint8_t>(D::Mode::Snapshot));
        shared.macro_md.notes_by[0].store(10);
        const std::vector<std::string> out = Window();
        CHECK_FALSE(Has(out, "Macro memory reads (MD,"));
        CHECK_FALSE(Has(out, "Macro memory reads by cause (MD,"));
        CHECK(shared.macro_md.notes_by[0].load() == 0);
        CHECK(shared.macro_md.reads.load() == 0);
    }
    NewGame("1,engine");
    shared.macro_md.mode.store(static_cast<std::uint8_t>(D::Mode::Snapshot));
    CHECK(Has(Window(), "Macro memory reads (MD,"));
    // The mechanism is gone (the split stopped): the lines go with it.
    shared.macro_md.mode.store(0);
    {
        const std::vector<std::string> out = Window();
        CHECK_FALSE(Has(out, "Macro memory reads (MD,"));
        CHECK_FALSE(Has(out, "Macro memory reads by cause (MD,"));
    }
    NewGame("3");
    shared.macro_md.pages.store(0);
    shared.macro_md.differences_total.store(0);
}

TEST_CASE("BackStats levels: the macro_on_back line prints while a front state runs the policy, right after the macro "
          "memory read lines; escapes, demotions and verify differences are its alarm",
          "[back-stats][macro-on-back]") {
    namespace O = MacroOnBack;
    NewGame("3");
    // Policy off (no front state runs it): the window is taken, nothing is printed.
    shared.macro_on_back.calls.store(5);
    CHECK_FALSE(Has(Window(), "Macros run on the back"));
    CHECK(shared.macro_on_back.calls.load() == 0);
    // One window of ten seconds on a clock of 3000 ticks per microsecond (after Age).
    shared.macro_on_back.mode.store(static_cast<std::uint8_t>(O::Mode::Verify));
    shared.macro_on_back.calls.store(14'000);
    shared.macro_on_back.reads.store(180'000);
    shared.macro_on_back.words.store(360'000);
    shared.macro_on_back.back_ticks.store(30'000'000);
    shared.macro_on_back.waits[static_cast<size_t>(O::WaitReason::RegisterRead)].store(200);
    shared.macro_on_back.wait_ticks[static_cast<size_t>(O::WaitReason::RegisterRead)].store(3'000'000);
    shared.macro_on_back.waits[static_cast<size_t>(O::WaitReason::CodeGeneration)].store(10);
    shared.macro_on_back.checks.store(3'500);
    std::vector<std::string> lines = Window();
    const std::string line = Find(lines, "Macros run on the back (macro_on_back=verify): ");
    REQUIRE_FALSE(line.empty());
    INFO(line);
    CHECK(line.find('\n') == std::string::npos);
    std::smatch rates; // the window is about ten seconds of the wall clock
    REQUIRE(std::regex_search(line, rates, std::regex{"calls ([0-9]+)/s, their memory reads ([0-9]+)/s \\(([0-9]+) "
                                                      "words/s\\), back time ([0-9]+) us/s, failed 0/s;"}));
    CHECK(std::abs(std::stoi(rates[1]) - 1'400) <= 2);
    CHECK(std::abs(std::stoi(rates[2]) - 18'000) <= 20);
    CHECK(std::abs(std::stoi(rates[3]) - 36'000) <= 40);
    CHECK(std::abs(std::stoi(rates[4]) - 1'000) <= 2);
    CHECK(Contains(line, "front waits for them (count/s, us/s): register read 20 100, write under shadow replay 0 0, "
                         "code change 1 0, escape 0 0;"));
    CHECK(Contains(line, "escapes so far 0, demotions so far 0 (both must be 0)"));
    CHECK(Contains(line, "verify: checked 350/s, differences outcome 0, read words 0,"));
    { // Right after the MD-0 simulation's line while no MD mechanism runs (its four lines come between otherwise).
        size_t position = 0;
        while (position < lines.size() && lines[position].rfind("Macro memory read simulation (MD-0,", 0) != 0) {
            ++position;
        }
        REQUIRE(position + 1 < lines.size());
        CHECK(lines[position + 1] == line);
    }
    CHECK(shared.macro_on_back.calls.load() == 0);
    CHECK(shared.macro_on_back.checks.load() == 0);
    CHECK(Contains(Find(Window(), "Macros run on the back"), "calls 0/s"));
    // The alarm: at level 1 the line prints only in the window where an escape, a demotion or a difference was added.
    NewGame("1");
    shared.macro_on_back.mode.store(static_cast<std::uint8_t>(O::Mode::On));
    CHECK_FALSE(Has(Window(), "Macros run on the back"));
    shared.macro_on_back.escapes_total.store(1);
    shared.macro_on_back.demotions_total.store(1);
    CHECK(Contains(Find(Window(), "Macros run on the back"), "escapes so far 1, demotions so far 1"));
    CHECK_FALSE(Has(Window(), "Macros run on the back"));
    shared.macro_on_back.differences_total.store(1);
    CHECK(Has(Window(), "Macros run on the back"));
    shared.macro_on_back.mode.store(0);
    shared.macro_on_back.escapes_total.store(0);
    shared.macro_on_back.demotions_total.store(0);
    shared.macro_on_back.differences_total.store(0);
    NewGame("3");
}

TEST_CASE("BackStats levels: the buffer commands line (PD-2 E1) prints at every level while the runtime stages (not direct); "
          "taken every window",
          "[back-stats][buffer-commands]") {
    namespace BC = VideoCommon::BufferCommands;
    NewGame("1");
    // Direct (the default): the window is taken, nothing is printed.
    BC::stats.scopes = 7;
    CHECK_FALSE(Has(Window(), "Buffer commands"));
    CHECK(BC::stats.scopes == 0);
    // Staged, one window of about ten seconds.
    BC::stats.mode = BC::Mode::Staged;
    BC::stats.scopes = 20'000;
    BC::stats.scopes_staged = 10'000;
    BC::stats.commands = 35'000;
    BC::stats.bytes = 2'000'000;
    BC::stats.replays = 12'000;
    BC::stats.forced[static_cast<size_t>(BC::FlushReason::SchedulerRenderPass)] = 2'000;
    BC::stats.verify_differences_total = 0;
    std::vector<std::string> lines = Window();
    const std::string line = Find(lines, "Buffer commands (PD-2 E1, draw-path-plan 29, buffer_commands=staged): ");
    REQUIRE_FALSE(line.empty());
    INFO(line);
    CHECK(line.find('\n') == std::string::npos);
    std::smatch rates; // the window is about ten seconds of the wall clock
    REQUIRE(std::regex_search(line, rates, std::regex{"draws ([0-9]+)/s, staged ([0-9]+)/s; per staged draw: commands "
                                                      "3\\.5, bytes 200\\.0, replays 1\\.2;"}));
    CHECK(std::abs(std::stoi(rates[1]) - 2'000) <= 4);
    CHECK(std::abs(std::stoi(rates[2]) - 1'000) <= 2);
    CHECK(Contains(line, "replayed early by caller: scheduler record 0/s, render pass 200/s"));
    CHECK(Contains(line, "verify: commands 0/s, differences 0/s, so far 0 (must be 0)"));
    { // Right after the Threads line at this level (3.38: the lines between are of higher levels).
        size_t position = 0;
        while (position < lines.size() && lines[position].rfind("Threads: ", 0) != 0) {
            ++position;
        }
        REQUIRE(position + 1 < lines.size());
        CHECK(lines[position + 1] == line);
    }
    CHECK(BC::stats.scopes == 0);
    CHECK(BC::stats.forced == std::array<std::uint64_t, BC::FlushReasonCount>{});
    CHECK(Contains(Find(Window(), "Buffer commands"), "draws 0/s"));
    BC::stats = {};
    CHECK_FALSE(Has(Window(), "Buffer commands"));
    NewGame("3");
}

TEST_CASE("BackStats levels: the render thread line (PD-2 E2) prints at every level while render_thread is not off, right "
          "after the buffer commands line; taken every window, its owner checks kept",
          "[back-stats][render-thread]") {
    namespace RT = VideoCommon::RenderThread;
    namespace BC = VideoCommon::BufferCommands;
    NewGame("1");
    // Off (the default): the window is taken, nothing is printed.
    RT::stats.lent.store(7);
    CHECK_FALSE(Has(Window(), "Render thread"));
    CHECK(RT::stats.lent.load() == 0);
    // On, one window of about ten seconds, with the buffer commands line before it.
    BC::stats.mode = BC::Mode::Staged;
    RT::stats.mode.store(static_cast<std::uint8_t>(RT::Mode::On));
    RT::stats.lent.store(20'000);
    RT::stats.high_water.store(1);
    std::vector<std::string> lines = Window();
    const std::string line = Find(lines, "Render thread (PD-2 E2, draw-path-plan 29, render_thread=on): ");
    REQUIRE_FALSE(line.empty());
    INFO(line);
    CHECK(line.find('\n') == std::string::npos);
    std::smatch rates; // the window is about ten seconds of the wall clock
    REQUIRE(std::regex_search(line, rates, std::regex{"packets lent ([0-9]+)/s, packets posted 0/s, run in place 0/s;"}));
    CHECK(std::abs(std::stoi(rates[1]) - 2'000) <= 4);
    CHECK(Contains(line, "ring high-water 1 of 64"));
    CHECK(Contains(line, "owner checks (must be 0, process): on E 0, on R 0, third thread 0, draws off R 0"));
    { // Right after the buffer commands line.
        size_t position = 0;
        while (position < lines.size() && lines[position].rfind("Buffer commands (PD-2 E1,", 0) != 0) {
            ++position;
        }
        REQUIRE(position + 1 < lines.size());
        CHECK(lines[position + 1] == line);
    }
    CHECK(RT::stats.lent.load() == 0);
    CHECK(RT::stats.high_water.load() == 0);
    CHECK(Contains(Find(Window(), "Render thread"), "packets lent 0/s"));
    // An owner check failed: kept across windows.
    RT::stats.owner_third.store(3);
    CHECK(Contains(Find(Window(), "Render thread"), "third thread 3"));
    CHECK(Contains(Find(Window(), "Render thread"), "third thread 3"));
    RT::stats.owner_third.store(0);
    namespace RV = VideoCommon::RenderView;
    // On (E4): posted and lent draws by reason, the stream-write guard and the declared read-ahead leftover (process).
    namespace RP = VideoCommon::RenderPages;
    RT::stats.mode.store(static_cast<std::uint8_t>(RT::Mode::On));
    RV::checks.posted.store(30'000);
    RV::checks.lends[static_cast<std::size_t>(RV::LendReason::Indirect)].store(1'000);
    RP::counters.guard_catch_ups.store(500);
    RP::counters.read_ahead.store(2);
    const std::string on_line = Find(Window(), "Render thread");
    INFO(on_line);
    CHECK(Contains(on_line, "render_thread=on"));
    CHECK(Contains(on_line, "; posting (E4): draws posted "));
    CHECK(Contains(on_line, "lent by reason: indirect "));
    CHECK(Contains(on_line, "; stream writes: caught R up "));
    CHECK(Contains(on_line, "read ahead (declared leftover, process) 2"));
    CHECK_FALSE(Contains(on_line, "view (E3)"));
    CHECK(RV::checks.posted.load() == 0);
    CHECK(RP::counters.guard_catch_ups.load() == 0);
    CHECK(Contains(Find(Window(), "Render thread"), "lent by reason: none"));
    RP::counters.read_ahead.store(0);
    RT::stats.mode.store(static_cast<std::uint8_t>(RT::Mode::Off));
    BC::stats = {};
    CHECK_FALSE(Has(Window(), "Render thread"));
    NewGame("3");
}

TEST_CASE("BackStats levels: the split drains line says the acquires where native_acquire_fences=idle was in effect as "
          "quiet (32.202) and takes them",
          "[back-stats]") {
    NewGame("full");
    Add(shared.acquire_idle_as_quiet, 30);
    const std::string line = Find(Window(), "Split drains by caller");
    REQUIRE_FALSE(line.empty());
    INFO(line);
    std::smatch rate; // the window is about ten seconds of the wall clock
    REQUIRE(std::regex_search(line, rate, std::regex{"; unmet acquires with idle in effect as quiet \\(no read traps on "
                                                     "the channel, 32\\.202\\) ([0-9]+)/s$"}));
    CHECK(std::abs(std::stoi(rate[1]) - 3) <= 1);
    CHECK(shared.acquire_idle_as_quiet.load() == 0);
    CHECK(Contains(Find(Window(), "Split drains by caller"), "idle in effect as quiet (no read traps on the channel, "
                                                             "32.202) 0/s"));
}

TEST_CASE("BackStats levels: the split handoffs line says the front's publishes by cause (front_publish); taken every "
          "window",
          "[back-stats][ring-publish]") {
    auto& counters = VideoCommon::BackStats::shared.ring_publish;
    NewGame("1");
    counters.batch.store(10'000);
    counters.back_idle.store(30'000);
    counters.explicit_publishes.store(10'000);
    counters.words.store(500'000);
    const std::string line = Find(Window(), "Split handoffs:");
    REQUIRE_FALSE(line.empty());
    INFO(line);
    std::smatch rates; // the window is about ten seconds of the wall clock
    REQUIRE(std::regex_search(line, rates, std::regex{"; publishes ([0-9]+)/s \\(([0-9.]+) words each\\): batch ([0-9]+)/s, "
                                                      "back idle ([0-9]+)/s, explicit ([0-9]+)/s\\. Split front: "}));
    CHECK(std::abs(std::stoi(rates[1]) - 5'000) <= 10);
    CHECK(rates[2] == "10.0");
    CHECK(std::abs(std::stoi(rates[3]) - 1'000) <= 2);
    CHECK(std::abs(std::stoi(rates[4]) - 3'000) <= 6);
    CHECK(std::abs(std::stoi(rates[5]) - 1'000) <= 2);
    CHECK(counters.back_idle.load() == 0);
    CHECK(counters.words.load() == 0);
    CHECK(Contains(Find(Window(), "Split handoffs:"), "; publishes 0/s (0.0 words each): batch 0/s, back idle 0/s"));
    NewGame("3");
}

TEST_CASE("BackStats levels: the acquire answer line (C-3 relaxed) prints at every level while acquire_answer is not "
          "drain; taken every window",
          "[back-stats][acquire-answer]") {
    namespace AA = Tegra::Engines::AcquireAnswer;
    auto& counters = VideoCommon::BackStats::shared.acquire_answer;
    NewGame("1");
    // Drain (no notes): the window is taken, nothing is printed.
    counters.fresh.by_queued.store(7);
    CHECK_FALSE(Has(Window(), "Acquire answer"));
    CHECK(counters.fresh.by_queued.load() == 0);
    // Noted, one window of about ten seconds.
    counters.mode.store(static_cast<std::uint8_t>(AA::Mode::Noted));
    counters.fresh.seen.store(30'000);
    counters.fresh.by_queued.store(20'000);
    counters.fresh.drained[static_cast<std::size_t>(AA::Reason::UnsupportedOp)].store(10'000);
    counters.poll_waits.store(5'000);
    counters.fresh.by_published[static_cast<std::size_t>(AA::Producer::QmdAdd)].store(10'000);
    const std::string line = Find(Window(), "Acquire answer (C-3 relaxed, draw-path-plan 27): acquire_answer=noted; ");
    REQUIRE_FALSE(line.empty());
    INFO(line);
    CHECK(line.find('\n') == std::string::npos);
    std::smatch rates; // the window is about ten seconds of the wall clock
    REQUIRE(std::regex_search(line, rates, std::regex{"fresh [0-9]+/s: met by a queued release ([0-9]+)/s, met by a "
                                                      "published release: puller 0/s, QMD 0/s, QMD add ([0-9]+)/s"}));
    CHECK(std::abs(std::stoi(rates[1]) - 2'000) <= 4);
    CHECK(std::abs(std::stoi(rates[2]) - 1'000) <= 2);
    REQUIRE(std::regex_search(line, rates, std::regex{"waits without a drain ([0-9]+)/s"}));
    CHECK(std::abs(std::stoi(rates[1]) - 500) <= 2);
    CHECK(Contains(line, "verify: late 0, unlanded (an error) 0, wrong (an error) 0, decreased (the monotone "
                         "assumption broke) 0 in the window"));
    CHECK(counters.fresh.seen.load() == 0);
    CHECK(Contains(Find(Window(), "Acquire answer"), "fresh 0/s"));
    // Verify: the disagreements of the window, by kind.
    counters.mode.store(static_cast<std::uint8_t>(AA::Mode::Verify));
    counters.disagreements[static_cast<std::size_t>(AA::Disagreement::Unlanded)].store(2);
    const std::string verify_line = Find(Window(), "Acquire answer");
    CHECK(Contains(verify_line, "acquire_answer=verify (what noted would do; every acquire still drains)"));
    CHECK(Contains(verify_line, "unlanded (an error) 2, wrong"));
    counters.mode.store(0);
    CHECK_FALSE(Has(Window(), "Acquire answer"));
    NewGame("3");
}

TEST_CASE("BackStats levels: the GPU waits by origin line follows the back thread waits, only with its group or level "
          "(draw-path-plan 13)",
          "[back-stats][gpu-waits]") {
    namespace W = GpuWaitOrigins;
    NewGame("3");
    W::Take(shared.gpu_waits);
    // One window of ten seconds on a clock of 3000 ticks per microsecond (after Age).
    const auto origin = [](W::Origin o) -> W::Cell& { return shared.gpu_waits.scheduler[static_cast<size_t>(o)]; };
    origin(W::Origin::Fence).count.store(1270);
    origin(W::Origin::Fence).ticks.store(60'000'000);
    origin(W::Origin::Present).count.store(50);
    origin(W::Origin::Present).ticks.store(180'000'000);
    origin(W::Origin::BufferCache).count.store(10);
    origin(W::Origin::Other).count.store(90);
    shared.gpu_waits.sync[2][0].count.store(30);
    shared.gpu_waits.sync[2][0].ticks.store(45'000'000);
    shared.gpu_waits.sync[Core::Hardware::NUM_CPU_CORES][1].count.store(70);
    shared.gpu_waits.sync[Core::Hardware::NUM_CPU_CORES][1].ticks.store(90'000'000);
    std::vector<std::string> lines = Window();
    std::string line = Find(lines, "GPU waits off the back thread by origin (GW,");
    REQUIRE_FALSE(line.empty());
    size_t position = 0;
    while (position < lines.size() && lines[position].rfind("Back thread waits:", 0) != 0) {
        ++position;
    }
    REQUIRE(position + 1 < lines.size());
    CHECK(lines[position + 1] == line);
    CHECK(line.find('\n') == std::string::npos);
    const auto close_to = [](const std::string& text, int expected) { return std::abs(std::stoi(text) - expected) <= 5; };
    std::smatch cells;
    REQUIRE(std::regex_search(line, cells, std::regex{"fence \\(InnerFence::Wait\\) ([0-9.]+)/s ([0-9]+) us/s, presentation "
                                                      "\\(vk_swapchain.cpp\\) ([0-9.]+)/s ([0-9]+) us/s, buffer cache runtime "
                                                      "\\(BufferCacheRuntime::Wait\\) ([0-9.]+)/s ([0-9]+) us/s, other ([0-9.]+)/s "}));
    CHECK(std::abs(std::stod(cells[1]) - 127.0) <= 1.5);
    CHECK(close_to(cells[2], 2000));
    CHECK(std::abs(std::stod(cells[3]) - 5.0) <= 0.1);
    CHECK(close_to(cells[4], 6000));
    CHECK(std::abs(std::stod(cells[5]) - 1.0) <= 0.1);
    CHECK(std::abs(std::stod(cells[7]) - 9.0) <= 0.2);
    std::smatch rows;
    REQUIRE(std::regex_search(line, rows, std::regex{"core 2 ([0-9.]+)/s ([0-9]+) us/s \\| ([0-9.]+)/s ([0-9]+) us/s"}));
    CHECK(std::abs(std::stod(rows[1]) - 3.0) <= 0.1);
    CHECK(close_to(rows[2], 1500));
    CHECK(std::abs(std::stod(rows[3])) <= 0.1);
    REQUIRE(std::regex_search(line, rows, std::regex{"other threads ([0-9.]+)/s ([0-9]+) us/s \\| ([0-9.]+)/s ([0-9]+) us/s"}));
    CHECK(std::abs(std::stod(rows[3]) - 7.0) <= 0.2);
    CHECK(close_to(rows[4], 3000));
    // The window took them: the next one is empty. Out of the level the line is not printed and its counters are not
    // taken (3.38: its timers run only while it prints; set here by hand, they wait for the drain).
    CHECK(origin(W::Origin::Fence).count.load() == 0);
    CHECK(shared.gpu_waits.sync[2][0].ticks.load() == 0);
    for (const char* value : {"1", "2"}) {
        INFO(value);
        NewGame(value);
        origin(W::Origin::Present).count.store(5);
        CHECK_FALSE(Has(Window(), "GPU waits off the back thread by origin"));
        CHECK(origin(W::Origin::Present).count.load() == 5);
    }
    NewGame("1,held");
    CHECK(Has(Window(), "GPU waits off the back thread by origin (GW,"));
    NewGame("3");
}

TEST_CASE("BackStats waits: the origin timer counts by the scope, off the draw thread, only while its line prints "
          "(draw-path-plan 13)",
          "[back-stats][gpu-waits]") {
    namespace W = GpuWaitOrigins;
    const auto origin = [](W::Origin o) -> W::Cell& { return shared.gpu_waits.scheduler[static_cast<size_t>(o)]; };
    const auto total = [&] {
        u64 sum = 0;
        for (size_t o = 0; o < W::OriginCount; ++o) {
            sum += origin(static_cast<W::Origin>(o)).count.load();
        }
        return sum;
    };
    is_draw_thread = false;
    NewGame("1");
    W::Take(shared.gpu_waits);
    {
        // The basic level does not print the line: the scope and the timer do nothing.
        const WaitOriginScope scope{W::Origin::Fence};
        CHECK(wait_origin == W::Origin::Other);
        const OriginWaitTimer timer;
    }
    CHECK(total() == 0);
    NewGame("3");
    W::Take(shared.gpu_waits);
    {
        const OriginWaitTimer plain; // no scope: the rest
    }
    CHECK(origin(W::Origin::Other).count.load() == 1);
    {
        const WaitOriginScope outer{W::Origin::Fence};
        CHECK(wait_origin == W::Origin::Fence);
        {
            const WaitOriginScope inner{W::Origin::Present};
            const OriginWaitTimer timer;
        }
        CHECK(wait_origin == W::Origin::Fence); // the inner scope gave it back
        const OriginWaitTimer timer;
    }
    CHECK(wait_origin == W::Origin::Other);
    CHECK(origin(W::Origin::Present).count.load() == 1);
    CHECK(origin(W::Origin::Fence).count.load() == 1);
    CHECK(origin(W::Origin::Other).count.load() == 1);
    // The draw thread has its own counters (Wait(tick, also inside Finish)): not these.
    is_draw_thread = true;
    {
        const WaitOriginScope scope{W::Origin::BufferCache};
        const OriginWaitTimer timer;
    }
    is_draw_thread = false;
    CHECK(origin(W::Origin::BufferCache).count.load() == 0);
    // The time of the wait is counted.
    {
        const WaitOriginScope scope{W::Origin::BufferCache};
        const OriginWaitTimer timer;
        std::this_thread::sleep_for(std::chrono::milliseconds{2});
    }
    CHECK(origin(W::Origin::BufferCache).count.load() == 1);
    CHECK(origin(W::Origin::BufferCache).ticks.load() > 0);
    // A group asks for the line too.
    NewGame("1,held");
    W::Take(shared.gpu_waits);
    {
        const WaitOriginScope scope{W::Origin::Fence};
        const OriginWaitTimer timer;
    }
    CHECK(origin(W::Origin::Fence).count.load() == 1);
    W::Take(shared.gpu_waits);
    NewGame("3");
}

TEST_CASE("BackStats waits: a wait for a sync operation counts by the guest core the thread noted and by the caller, only "
          "while its line prints (draw-path-plan 13)",
          "[back-stats][gpu-waits]") {
    namespace W = GpuWaitOrigins;
    constexpr size_t other_threads = Core::Hardware::NUM_CPU_CORES;
    const auto cell = [](size_t core, W::SyncCaller caller) -> W::Cell& {
        return shared.gpu_waits.sync[core][static_cast<size_t>(caller)];
    };
    const u32 saved_core = guest_core;
    NewGame("1");
    W::Take(shared.gpu_waits);
    guest_core = 1;
    {
        // The basic level does not print the line: the scope and the timer do nothing.
        const SyncReadScope scope;
        CHECK_FALSE(sync_wait_is_read);
        const SyncWaitTimer timer;
    }
    CHECK(cell(1, W::SyncCaller::Read).count.load() == 0);
    CHECK(cell(1, W::SyncCaller::Other).count.load() == 0);
    NewGame("3");
    W::Take(shared.gpu_waits);
    {
        const SyncWaitTimer timer; // a caller that is not the read path
    }
    CHECK(cell(1, W::SyncCaller::Other).count.load() == 1);
    CHECK(cell(1, W::SyncCaller::Read).count.load() == 0);
    {
        const SyncReadScope scope;
        CHECK(sync_wait_is_read);
        const SyncWaitTimer timer;
        std::this_thread::sleep_for(std::chrono::milliseconds{2});
    }
    CHECK_FALSE(sync_wait_is_read); // the scope gave it back
    CHECK(cell(1, W::SyncCaller::Read).count.load() == 1);
    CHECK(cell(1, W::SyncCaller::Read).ticks.load() > 0);
    CHECK(cell(1, W::SyncCaller::Other).count.load() == 1);
    // A thread that never noted a guest core is the last row.
    guest_core = other_threads;
    {
        const SyncReadScope scope;
        const SyncWaitTimer timer;
    }
    CHECK(cell(other_threads, W::SyncCaller::Read).count.load() == 1);
    CHECK(cell(1, W::SyncCaller::Read).count.load() == 1);
    // A group asks for the line too.
    NewGame("1,held");
    W::Take(shared.gpu_waits);
    {
        const SyncWaitTimer timer;
    }
    CHECK(cell(other_threads, W::SyncCaller::Other).count.load() == 1);
    W::Take(shared.gpu_waits);
    guest_core = saved_core;
    NewGame("3");
}

TEST_CASE("BackStats levels: Describe says off, or the level, groups and verify", "[back-stats]") {
    const auto read = [](const char* value) {
        return BackStatsSelection::FromVariable(value, Core::StatsEnvEnabled(value));
    };
    CHECK(BackStatsSelection::Describe(read(nullptr)) == "off");
    CHECK(BackStatsSelection::Describe(read("0")) == "off");
    CHECK(BackStatsSelection::Describe(read("1")) == "basic");
    CHECK(BackStatsSelection::Describe(read("3,mesh,storage,verify")) == "full +storage,mesh +verify");
    CHECK(BackStatsSelection::Describe(read("perf")) == "basic +perf");
}

// L4-0 (docs/draw-path-plan.md 32.49, 32.53, L4-D13): the post entry span of a posted draw has its name on the spans line,
// between the lock wait and the setup.
TEST_CASE("BackStats spans: the post entry bucket is named on the draw spans line", "[back-stats]") {
    NewGame("2");
    (void)Window();
    draw_thread.draw[BackStats::PostEntry] += 1000;
    const std::string line = Find(Window(), "Back thread draw spans");
    REQUIRE_FALSE(line.empty());
    CHECK(Contains(line, ", lock wait "));
    CHECK(Contains(line, ", post entry "));
    CHECK(line.find(", lock wait ") < line.find(", post entry "));
    CHECK(line.find(", post entry ") < line.find(", capture handles "));
    CHECK(line.find(", capture handles ") < line.find(", setup "));
    CHECK_FALSE(Contains(line, "(null)"));
}

// docs/critical-path-study.md 10.95: with render_thread=on, E stamps the start of a posted draw and may then wait (a slot,
// a lock) while R plays an earlier packet. R's Mark must measure from its own start (RenderSpans), not from E's stamp,
// and must leave E's spans alone; the report prints both segments with the same names.
TEST_CASE("BackStats spans: R's half of a posted draw has spans of its own, apart from E's wait", "[back-stats]") {
    NewGame("2");
    (void)Window();
    draw_thread = DrawThread{};
    std::atomic<int> step{0};
    std::thread e{[&] {
        draw_thread.last = Stamp(); // as TryPostDraw
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        step.store(1, std::memory_order_release); // R plays while E is still inside its span
        while (step.load(std::memory_order_acquire) != 2) {
            std::this_thread::yield();
        }
        Mark(BackStats::PostEntry);
    }};
    std::thread r{[&] {
        while (step.load(std::memory_order_acquire) != 1) {
            std::this_thread::yield();
        }
        {
            const RenderSpans spans; // as PlayDraw
            Mark(BackStats::Handles);
        }
        step.store(2, std::memory_order_release);
    }};
    e.join();
    r.join();
    const u64 e_wait = draw_thread.draw[BackStats::PostEntry];
    const u64 r_handles = shared.render_spans[BackStats::Handles].load();
    INFO("E post entry " << e_wait << " ticks, R handles " << r_handles << " ticks");
    CHECK(r_handles > 0);
    CHECK(r_handles * 10 < e_wait); // R's span is below a tenth of E's 50 ms wait: below 5 ms
    CHECK(draw_thread.draw[BackStats::Handles] == 0);
    CHECK(draw_thread.draw[BackStats::Tail] == 0);
    CHECK(span_collector == &draw_thread); // this thread was never redirected
    const std::string line = Find(Window(), "Back thread draw spans");
    REQUIRE_FALSE(line.empty());
    CHECK(Contains(line, ": on E: flush work "));
    CHECK(Contains(line, "; on R: flush work "));
    CHECK(shared.render_spans[BackStats::Handles].load() == 0); // the report took it
    draw_thread = DrawThread{};
}

// ---- docs/back-thread-split-plan.md 3.38: what each level measures ----------------------------------------------------

TEST_CASE("BackStats cost: an alarm below its line's level prints the alarm's field only, never zeros for the rest",
          "[back-stats]") {
    // The rest of these lines is measured at their own level or group only: the short form says n/a instead.
    struct Short {
        const char* head;
        std::function<void()> trip;
        const char* field;
        const char* not_there; ///< a field of the full line that must not print as a number
    };
    namespace O = MacroOnBack;
    const std::vector<Short> shorts{
        {"Draw ends (D4):",
         [] { ++draw_thread.draw_end.ends[static_cast<size_t>(DrawEndOutcomes::Outcome::ExecutionFailed)]; },
         "Draw ends (D4): execution failed 0/s (alarm; ", "not sent by the front"},
        {"Upload path (P8, metric 13):", [] { Add(shared.astc_transcode_allocation_failures, 1); },
         "temporary allocation failures so far ", "uploads/s timed"},
        {"Native storage bindings (7.9.2):", [] { NoteBindingMemoMismatch(BindingMemoKind::Uniform); },
         "memo mismatches so far (every hit checked): native storage ", "per draw"},
        {"Native storage windows (7.9.19):", [] { Add(shared.native_ssbo_multi_range, 10); },
         "(guard, expected 0) 1/s (alarm; ", "written bindings mark"},
        {"[Mesh] pipelines:", [] { MeshStats::Add(MeshStats::Get().draw_refusals[1]); },
         "[Mesh] pipelines: 1 task or mesh pipelines or draws refused (alarm; ", "task 0, mesh 0"},
        {"Macros run on the back",
         [] {
             shared.macro_on_back.mode.store(static_cast<std::uint8_t>(O::Mode::On));
             (void)Window(); // the report's memory of the process totals catches up with what earlier cases left
             shared.macro_on_back.mode.store(static_cast<std::uint8_t>(O::Mode::On));
             shared.macro_on_back.escapes_total.fetch_add(1);
         },
         "Macros run on the back (macro_on_back=on): escapes so far ", "calls "},
    };
    for (const Short& alarm : shorts) {
        INFO(alarm.head);
        NewGame("1");
        alarm.trip();
        const std::string line = Find(Window(), alarm.head);
        INFO(line);
        CHECK(Contains(line, alarm.field));
        CHECK(Contains(line, "the rest of the line is not measured at this level: n/a)"));
        CHECK_FALSE(Contains(line, alarm.not_there));
        shared.macro_on_back.mode.store(0);
    }
    // The process total of the escapes goes back to what the other cases expect, and the report's memory of it with it.
    shared.macro_on_back.escapes_total.fetch_sub(1);
    shared.macro_on_back.mode.store(static_cast<std::uint8_t>(O::Mode::On));
    (void)Window();
    shared.macro_on_back.mode.store(0);
    // At its own level the line is the full one, without the note.
    NewGame("3");
    ++draw_thread.draw_end.ends[static_cast<size_t>(DrawEndOutcomes::Outcome::ExecutionFailed)];
    const std::string full = Find(Window(), "Draw ends (D4):");
    CHECK(Contains(full, "not sent by the front"));
    CHECK_FALSE(Contains(full, "not measured"));
}

TEST_CASE("BackStats cost: the spans field of the basic line is n/a unless the spans are measured", "[back-stats]") {
    for (const auto& [value, measured] : std::array<std::pair<const char*, bool>, 4>{
             {{"1", false}, {"1,textures", true}, {"2", true}, {"1,storage", false}}}) {
        INFO(value);
        NewGame(value);
        draw_thread.draw[BackStats::Pipeline] += 3'000'000;
        const std::string line = Find(Window(), "Back thread: ");
        CHECK(Contains(line, "us/draw, spans n/a)") == !measured);
        CHECK(SpanProbes() == measured);
    }
    NewGame("3");
}

TEST_CASE("BackStats cost: the census of the images is asked only while its line prints", "[back-stats]") {
    // 3.38: the request makes the texture cache's thread walk every image at its next frame.
    NewGame("1");
    const u64 asked = shared.video_memory_requested.load();
    (void)Window();
    (void)Window();
    CHECK(shared.video_memory_requested.load() == asked);
    NewGame("1,textures");
    const u64 asked_textures = shared.video_memory_requested.load();
    (void)Window();
    CHECK(shared.video_memory_requested.load() == asked_textures + 1);
    NewGame("3");
}

TEST_CASE("BackStats cost: the probes of the header gates answer as the lines they feed", "[back-stats]") {
    UseSelection("1");
    CHECK_FALSE(SpanProbes());
    CHECK_FALSE(LockProbes());
    CHECK_FALSE(GuestCallbackProbes());
    UseSelection("2");
    CHECK(SpanProbes());
    CHECK(LockProbes());
    CHECK(GuestCallbackProbes());
    UseSelection("1,held");
    CHECK_FALSE(SpanProbes());
    CHECK(LockProbes());
    UseSelection("1,textures");
    CHECK(SpanProbes());
    CHECK_FALSE(LockProbes());
    UseSelection("0");
    CHECK_FALSE(SpanProbes());
    CHECK_FALSE(LockProbes());
    CHECK_FALSE(GuestCallbackProbes());
    UseSelection("3");
}

TEST_CASE("BackStats cost: the policy lines print only with their policy", "[back-stats][policy-lines]") {
    // 3.38: the GPU-written list line prints with gpu_written_lists cut or indirect only, the read back lines with
    // native_read_back other than fence only. The policies are read once per process: the other cases run in children (1:
    // gpu_written_lists off; 2: native_read_back fence).
    const char* const child = std::getenv("BSH_POLICY_CHILD");
    if (child == nullptr) {
        NewGame("2");
        const std::vector<std::string> lines = Window();
        CHECK(Has(lines, "QMD reads (qmd_read")); // always on (E1-B)
        CHECK(Has(lines, "GPU-written command lists (15.13):")); // gpu_written_lists=indirect by default (32.215)
        CHECK(Has(lines, "Read back (native_read_back=trap-early)")); // trap-early by default (32.215)
        CHECK(Has(lines, "Read back early (native_read_back=trap-early)"));
        CHECK(Has(lines, "Inline upload runs (inline_upload_runs=run)")); // always on (E1-B)
        CHECK_FALSE(Has(lines, "Fence post (")); // posted_fence=off by default (10.147 FN1)
        CHECK_FALSE(Has(lines, "Handle table read (")); // handle_table_read=lend by default (10.144 HT2)
        CHECK(Has(lines, "Read landing (read_landing=batch):")); // read_landing=batch by default (10.171 item 2)
        {
            // docs/critical-path-study.md 10.163 LR1: the line prints at the medium level (storage) while read_landing=batch
            // (the default since 10.171 item 2), and takes the window's counters (ticks over 3000 per microsecond, ten seconds).
            REQUIRE(Core::Policy::Session().read_landing == Core::Policy::ReadLanding::Batch);
            NewGame("2");
            Add(shared.read_landing_batches, 20);
            Add(shared.read_landing_entries, 60);
            Max(shared.read_landing_entries_max, 7);
            Add(shared.read_landing_photos, 30);
            Add(shared.read_landing_held, 300);
            Max(shared.read_landing_held_max, 40);
            Add(shared.read_landing_ticks, 3000 * 500);
            Max(shared.read_landing_ticks_max, 3000 * 90);
            Add(shared.read_early_dropped_for_batch, 4);
            Add(shared.read_early_dropped_for_batch_bytes, 256);
            const std::string line = Find(Window(), "Read landing (read_landing=batch): ");
            REQUIRE_FALSE(line.empty());
            CHECK(Contains(line, "batches 2/s with 3.00 entries each (most 7); photos of the held CPU writes 3/s with 10.0 "
                                 "runs each (most 40); 25.0 us per batch (longest 90.0 us), 0.05 ms/s; early copies dropped "
                                 "for the batch 4 (256 bytes)"));
            CHECK(shared.read_landing_batches.load() == 0);
            CHECK(shared.read_landing_ticks_max.load() == 0);
            CHECK(shared.read_early_dropped_for_batch.load() == 0);
            CHECK(Contains(Find(Window(), "Read landing ("),
                           "batches 0/s with 0.00 entries each (most 0); photos of the held CPU writes 0/s with 0.0 runs each "
                           "(most 0); 0.0 us per batch (longest 0.0 us), 0.00 ms/s; early copies dropped for the batch 0 (0 "
                           "bytes)"));
        }
        const std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe");
        for (const char* arm : {"1 EDEN_POLICY=gpu_written_lists=off", "2 EDEN_POLICY=native_read_back=fence", "3 EDEN_POLICY=posted_fence=on",
                                "4 EDEN_POLICY=handle_table_read=verify", "5 EDEN_POLICY=read_landing=entry"}) {
            INFO(arm);
            const std::filesystem::path log =
                std::filesystem::temp_directory_path() / fmt::format("bsh-policy-child-{}.log", getpid());
            const int status = std::system(
                fmt::format("BSH_POLICY_CHILD={} '{}' '[policy-lines]' > '{}' 2>&1", arm, exe.string(), log.string())
                    .c_str());
            std::ifstream in{log};
            const std::string output{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
            std::filesystem::remove(log);
            INFO(output);
            CHECK(status == 0);
            CHECK(Contains(output, "All tests passed"));
        }
        NewGame("3");
        return;
    }
    if (std::string_view{child} == "2") {
        REQUIRE(Core::Policy::Session().native_read_back == Core::Policy::NativeReadBack::Fence);
        NewGame("2");
        const std::vector<std::string> lines = Window();
        CHECK_FALSE(Has(lines, "Read back (native_read_back="));
        CHECK_FALSE(Has(lines, "Read back wait (native_read_back="));
        CHECK_FALSE(Has(lines, "Read back early (native_read_back="));
        CHECK(Has(lines, "GPU-written command lists (15.13):"));
        return;
    }
    if (std::string_view{child} == "3") {
        // docs/critical-path-study.md 10.147 FN1: the line prints at the basic level while posted_fence is on, and takes its
        // counters; the order of the counters in the text is the table of render_view.h FormatFencePost's.
        REQUIRE(Core::Policy::Session().posted_fence == Core::Policy::PostedFence::On);
        NewGame("2");
        RenderView::fence_post_counters.skipped.store(30);
        RenderView::fence_post_counters.entries_reached[static_cast<size_t>(RenderView::FenceEntry::SyncPoint)].store(10);
        const std::vector<std::string> lines = Window();
        const std::string line = Find(lines, "Fence post (docs/critical-path-study.md 10.147 FN1, posted_fence=on): ");
        REQUIRE_FALSE(line.empty());
        CHECK(Contains(line, "ReleaseFences(false) skipped "));
        std::smatch rate; // the window is about ten seconds of the wall clock: 30 skips are about 3/s
        REQUIRE(std::regex_search(line, rate, std::regex{"skipped ([0-9]+)/s"}));
        CHECK(std::abs(std::stoi(rate[1]) - 3) <= 1);
        CHECK(RenderView::fence_post_counters.skipped.load() == 0);
        CHECK(RenderView::fence_post_counters.entries_reached[static_cast<size_t>(RenderView::FenceEntry::SyncPoint)].load() == 0);
        CHECK(Contains(Find(Window(), "Fence post ("), "skipped 0/s")); // the next window starts at zero
        return;
    }
    if (std::string_view{child} == "4") {
        // docs/critical-path-study.md 10.144 HT2: the line prints at the basic level while handle_table_read=verify, in the
        // order of HandleTableCopies::Counter, and takes the window's counters; the total of disagreements stays.
        REQUIRE(Core::Policy::Session().handle_table_read == Core::Policy::HandleTableRead::Verify);
        shared.gpu_lists.ht_disagree_total.store(9, std::memory_order_relaxed); // the old game's
        NewGame("2");
        CHECK(shared.gpu_lists.ht_disagree_total.load() == 0); // the new game starts at none
        auto& verify = shared.gpu_lists.ht_verify;
        for (size_t counter = 0; counter < verify.size(); ++counter) {
            Add(verify[counter], 10 * (counter + 1));
        }
        shared.gpu_lists.ht_disagree_total.store(5, std::memory_order_relaxed);
        const std::string line = Find(Window(), "Handle table read (docs/critical-path-study.md 10.144 HT2, handle_table_read=verify): ");
        REQUIRE_FALSE(line.empty());
        CHECK(Contains(line, "compared with the producers' page copies 1/s (3 B/s), disagree 2/s (5 in this game, must be 0); "
                             "not compared: covered in part 4/s, not registered 5/s, registered with no copy 6/s, changed "
                             "since the copy 7/s, copy tick not done 8/s"));
        for (const auto& counter : verify) {
            CHECK(counter.load() == 0);
        }
        CHECK(Contains(Find(Window(), "Handle table read ("), "compared with the producers' page copies 0/s (0 B/s), disagree 0/s (5 in this game"));
        return;
    }
    if (std::string_view{child} == "5") {
        // docs/critical-path-study.md 10.163 LR1: with read_landing=entry (the path of before 10.171 item 2) the line does
        // not print, and the window still takes the counters.
        REQUIRE(Core::Policy::Session().read_landing == Core::Policy::ReadLanding::Entry);
        NewGame("2");
        Add(shared.read_landing_batches, 20);
        Add(shared.read_early_dropped_for_batch, 4);
        CHECK_FALSE(Has(Window(), "Read landing ("));
        CHECK(shared.read_landing_batches.load() == 0);
        CHECK(shared.read_early_dropped_for_batch.load() == 0);
        return;
    }
    REQUIRE_FALSE(Core::Policy::Session().gpu_written_lists_cut);
    NewGame("1");
    const std::vector<std::string> lines = Window();
    CHECK_FALSE(Has(lines, "GPU-written command lists (15.13):"));
}

TEST_CASE("BackStats cost: the draw spans and the end of a prepared draw follow the spans' lines", "[back-stats][span-gate]") {
    // 3.38: Mark stamps only while a line of the spans prints (SpanProbes, not the process mode); PrepareDraw then ends
    // on its own stamp.
    UseSelection("1");
    draw_thread = DrawThread{};
    draw_thread.last = 1;
    Mark(BackStats::Pipeline);
    CHECK(draw_thread.draw[BackStats::Pipeline] == 0);
    CHECK(draw_thread.last == 1);
    CHECK(PrepareEndStamp() > 1); // a stamp of its own
    UseSelection("2");
    Mark(BackStats::Pipeline);
    CHECK(draw_thread.draw[BackStats::Pipeline] != 0);
    const u64 last = draw_thread.last;
    CHECK(last > 1);
    CHECK(PrepareEndStamp() == last); // the last span's end
    UseSelection("1,textures"); // the full texture split reads the spans too
    Mark(BackStats::Handles);
    CHECK(draw_thread.draw[BackStats::Handles] != 0);
    draw_thread = DrawThread{};
    UseSelection("3");
}

TEST_CASE("BackStats cost: a game with the statistics on asks the thread budget for the spin edges", "[back-stats]") {
    // 3.38: the Threads line reads the spin the GPU threads stamp; the overlay's wish is its own (common/thread_budget.h).
    Common::ThreadBudget::SetWanted(false);
    NewGame("1");
    CHECK(Common::ThreadBudget::Wanted());
    NewGame("0");
    CHECK_FALSE(Common::ThreadBudget::Wanted());
    NewGame("3");
    CHECK(Common::ThreadBudget::Wanted());
}

TEST_CASE("BackStats cost: the split front's drain waits print on the basic Split handoffs line, not on Cache locks",
          "[back-stats]") {
    // docs/back-thread-split-plan.md 3.39: the counters were basic, their text was on the medium "Cache locks" line.
    for (const char* value : {"1", "2"}) {
        INFO(value);
        NewGame(value);
        Add(shared.drains, 30);
        Add(shared.drain_ticks, 3'000'000'000ULL); // 1000 us/s at 3000 ticks per us over ten seconds
        Add(shared.space_ticks, 600'000'000ULL);
        const std::vector<std::string> lines = Window();
        const std::string handoffs = Find(lines, "Split handoffs:");
        INFO(handoffs);
        std::smatch front;
        REQUIRE(std::regex_search(handoffs, front,
                                  std::regex{R"(\. Split front: 3 drains/s waiting ([0-9]+) us/s, ring space ([0-9]+) us/s$)"}));
        // The two times over the same window and clock: their ratio is the ticks' (5 to 1).
        CHECK(std::stod(front[1]) == Catch::Approx(5.0 * std::stod(front[2])).epsilon(0.01));
        CHECK(std::stod(front[1]) > 0.0);
        CHECK_FALSE(Contains(Find(lines, "Cache locks:"), "Split front"));
        CHECK(shared.drains.load() == 0); // taken with the basic line
        CHECK(shared.drain_ticks.load() == 0);
    }
    NewGame("3");
}

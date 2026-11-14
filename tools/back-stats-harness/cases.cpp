// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Stats-B1 (docs/back-thread-split-plan.md 3.25): the REAL BackStats::Report and BeginSession of
// src/video_core/back_thread_stats.cpp (the .cpp itself is included, so the test also reaches the window clock in its
// anonymous namespace and ages it instead of sleeping four seconds), with the log captured: the only symbol the file
// leaves undefined here is Common::Log::FmtLogMessageImpl, defined below. Two sessions in one process; interval
// counters left over at the end of the first; the first windowed report of the second.

#include <array>
#include <chrono>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>

#include "video_core/back_thread_stats.cpp"

namespace {
std::vector<std::string> captured_lines;
std::vector<std::string> captured_functions;
} // namespace

namespace Common::Log {
void FmtLogMessageImpl(Class, Level, const char*, unsigned int, const char* function, fmt::string_view format,
                       const fmt::format_args& args) {
    captured_lines.push_back(fmt::vformat(format, args));
    captured_functions.emplace_back(function);
}
} // namespace Common::Log

namespace {
using namespace VideoCommon;
using namespace VideoCommon::BackStats;

constexpr u64 TOP_ADDRESS = 0xabc000;

/// The selection the real report runs with, as the variable would give it (on, through the real parser).
void UseSelection(const char* value) {
    selection = BackStatsSelection::FromVariable(value, Core::StatsEnvEnabled(value));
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

std::vector<std::string> RunReport() {
    captured_lines.clear();
    captured_functions.clear();
    Report();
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

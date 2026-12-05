// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// docs/speed-round.md V4.3 against the real video_core/shader_build_stats.h: the [Shaders] lines and the counters of
// the shader builds. Run by tools/frame-stats-harness (-O2, TSan, ASan+UBSan) and by the emulator's test target.
#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/shader_build_stats.h"
using namespace VideoCommon::ShaderBuildStats;

TEST_CASE("Shader load line: every count in its place, seconds with a dot", "[shader-build-stats]") {
    const LoadTotals t{.records = 1458, .graphics_built = 1300, .compute_built = 150, .failed = 2, .stale = 3,
                       .device = 4, .duplicates = 5, .seconds = 12.345, .threads = 15, .stopped = false};
    CHECK(FormatLoad(t) == "[Shaders] load: 1458 records read; 1300 graphics and 150 compute pipelines built, 2 failed; "
                           "skipped 3 by an older translation, 4 by a device feature, 5 duplicate keys; 12.35 s on 15 "
                           "threads");
}

TEST_CASE("Shader load line: an empty cache is zero records, and a stop is said", "[shader-build-stats]") {
    CHECK(FormatLoad(LoadTotals{.seconds = 0.004, .threads = 1}) ==
          "[Shaders] load: 0 records read; 0 graphics and 0 compute pipelines built, 0 failed; skipped 0 by an older "
          "translation, 0 by a device feature, 0 duplicate keys; 0.00 s on 1 threads");
    const std::string stopped = FormatLoad(LoadTotals{.records = 9, .seconds = 1.0, .threads = 2, .stopped = true});
    CHECK(stopped.ends_with("; 1.00 s on 2 threads; stopped before the end"));
}

TEST_CASE("Shader load line: what the load did with the file comes last", "[shader-build-stats]") {
    // docs/speed-round.md V7.2 item 3.
    const LoadTotals base{.records = 9, .seconds = 1.0, .threads = 2};
    const std::string head = "[Shaders] load: 9 records read; 0 graphics and 0 compute pipelines built, 0 failed; "
                             "skipped 0 by an older translation, 0 by a device feature, 0 duplicate keys; 1.00 s on 2 "
                             "threads";
    CHECK(FormatLoad(base) == head);
    LoadTotals t = base;
    t.file = LoadTotals::File::None;
    CHECK(FormatLoad(t) == head + "; no cache file");
    t.file = LoadTotals::File::NothingToRemove;
    t.bytes_before = 4096;
    CHECK(FormatLoad(t) == head + "; file kept, no record to remove, 4096 bytes");
    t.file = LoadTotals::File::Rewritten;
    t.removed = 6;
    t.removed_failed = 1;
    t.removed_stale = 2;
    t.removed_duplicates = 3;
    t.bytes_after = 1000;
    CHECK(FormatLoad(t) == head + "; file rewritten without 6 records (1 failed, 2 by an older translation, 3 duplicate "
                                  "keys), 4096 -> 1000 bytes");
    t.file = LoadTotals::File::NotRewritten;
    t.reason = "the load was stopped";
    t.stopped = true;
    CHECK(FormatLoad(t) == head + "; stopped before the end; file not rewritten (the load was stopped), 4096 bytes");
    t.stopped = false;
    t.file = LoadTotals::File::RewriteFailed;
    CHECK(FormatLoad(t) == head + "; file not rewritten: the rewrite failed (the error above), the old file is kept, "
                                  "4096 bytes");
}

namespace {
constexpr std::uint64_t Ms = 1'000'000;

Build Make(Event event, std::uint64_t total_ns, std::initializer_list<std::uint64_t> programs = {},
           std::array<std::uint64_t, StageCount> stages = {}) {
    Build b{.event = event};
    for (const std::uint64_t hash : programs) {
        b.AddProgram(hash);
    }
    b.stage_ns = stages;
    b.total_ns = total_ns;
    return b;
}

const EventCounters& At(const Counters& c, Event event) {
    return c.events[static_cast<std::size_t>(event)];
}

std::uint64_t StageOf(const Build& b, Stage stage) {
    return b.stage_ns[static_cast<std::size_t>(stage)];
}
} // namespace

TEST_CASE("Shader build record: count, sum, longest and stages by event; a load build is not counted",
          "[shader-build-stats]") {
    Counters c;
    CHECK_FALSE(Record(c, Make(Event::GraphicsSync, 3 * Ms, {0x11}, {1, 2, 0, 0, 0})).has_value());
    CHECK_FALSE(Record(c, Make(Event::GraphicsSync, 7 * Ms, {0x22}, {0, 4, 3, 0, 0})).has_value());
    CHECK_FALSE(Record(c, Make(Event::Compute, 2 * Ms)).has_value());
    CHECK_FALSE(Record(c, Make(Event::Load, 900 * Ms)).has_value());
    const EventCounters& g = At(c, Event::GraphicsSync);
    CHECK(g.count.load() == 2);
    CHECK(g.total_ns.load() == 10 * Ms);
    CHECK(g.max_ns.load() == 7 * Ms);
    CHECK(g.stage_ns[0].load() == 1);
    CHECK(g.stage_ns[1].load() == 6);
    CHECK(g.stage_ns[2].load() == 3);
    CHECK(At(c, Event::Compute).count.load() == 1);
    CHECK(At(c, Event::Load).count.load() == 0);
    CHECK(At(c, Event::Load).total_ns.load() == 0);
    CHECK(c.slow.load() == 0);
}

TEST_CASE("Shader build record: a line only strictly above 50 ms", "[shader-build-stats]") {
    Counters c;
    CHECK_FALSE(Record(c, Make(Event::Compute, SlowNs)).has_value());
    const auto line = Record(c, Make(Event::Compute, SlowNs + 1, {0xabc}));
    REQUIRE(line.has_value());
    CHECK(line->starts_with("[Shaders] slow: compute 50.0 ms on the back thread; programs 0000000000000abc;"));
    CHECK(c.slow.load() == 1);
    CHECK(c.slow_lines.load() == 1);
}

TEST_CASE("Shader build record: 200 slow lines per session, the rest counted, a new session starts again",
          "[shader-build-stats]") {
    Counters c;
    for (std::uint64_t i = 1; i <= SlowLineLimit; ++i) {
        const auto line = Record(c, Make(Event::GraphicsWait, 60 * Ms));
        REQUIRE(line.has_value());
        CHECK(line->ends_with("; slow line " + std::to_string(i) + " of at most 200 this session"));
    }
    CHECK_FALSE(Record(c, Make(Event::GraphicsWait, 60 * Ms)).has_value());
    CHECK_FALSE(Record(c, Make(Event::ComputeWait, 70 * Ms)).has_value());
    CHECK(c.slow_over_limit.load() == 2);
    CHECK(c.slow.load() == SlowLineLimit + 2);
    const Totals t = Take(c);
    CHECK(t.slow_lines == SlowLineLimit);
    CHECK(t.slow_over_limit == 2);
    CHECK(t.slow == SlowLineLimit + 2);
    c.Reset();
    CHECK(At(c, Event::GraphicsWait).count.load() == 0);
    const auto again = Record(c, Make(Event::GraphicsWait, 60 * Ms));
    REQUIRE(again.has_value());
    CHECK(again->ends_with("; slow line 1 of at most 200 this session"));
    CHECK(c.slow_over_limit.load() == 0);
}

TEST_CASE("Shader build totals: taken once per report; the session's line counts stay", "[shader-build-stats]") {
    Counters c;
    (void)Record(c, Make(Event::GraphicsWorker, 80 * Ms, {1}, {0, 50 * Ms, 20 * Ms, 5 * Ms, 5 * Ms}));
    (void)Record(c, Make(Event::NewProgram, 4 * Ms));
    const Totals first = Take(c);
    const auto& w = first.events[static_cast<std::size_t>(Event::GraphicsWorker)];
    CHECK(w.count == 1);
    CHECK(w.total_ns == 80 * Ms);
    CHECK(w.max_ns == 80 * Ms);
    CHECK(w.stage_ns[static_cast<std::size_t>(Stage::Translation)] == 50 * Ms);
    CHECK(first.events[static_cast<std::size_t>(Event::NewProgram)].count == 1);
    CHECK(first.slow == 1);
    CHECK(first.slow_lines == 1);
    const Totals second = Take(c);
    for (const auto& e : second.events) {
        CHECK(e.count == 0);
        CHECK(e.total_ns == 0);
        CHECK(e.max_ns == 0);
    }
    CHECK(second.slow == 0);
    CHECK(second.slow_lines == 1);
}

TEST_CASE("Shader slow line: a build names its programs and stages, a wait has no stages", "[shader-build-stats]") {
    const Build build = Make(Event::GraphicsSync, 312'449'000, {0x0123456789abcdefULL, 0xfedcba9876543210ULL},
                             {1'200'000, 200'100'000, 80'000'000, 30'000'000, 0});
    CHECK(FormatSlow(build, 3) ==
          "[Shaders] slow: graphics-sync 312.4 ms on the back thread; programs 0123456789abcdef fedcba9876543210; "
          "environment 1.2 ms, translation 200.1 ms, SPIR-V 80.0 ms, module 30.0 ms, driver 0.0 ms; slow line 3 of at "
          "most 200 this session");
    CHECK(FormatSlow(Make(Event::ComputeWait, 75 * Ms, {0x5}), 1) ==
          "[Shaders] slow: compute-wait 75.0 ms on the Vulkan worker; programs 0000000000000005; a wait, no stages; "
          "slow line 1 of at most 200 this session");
    CHECK(FormatSlow(Make(Event::GraphicsWorker, 51 * Ms), 2).starts_with(
        "[Shaders] slow: graphics-worker 51.0 ms on the translation worker; programs none;"));
    CHECK(FormatSlow(Make(Event::GraphicsDriver, 51 * Ms), 2).starts_with(
        "[Shaders] slow: graphics-driver 51.0 ms on the pipeline worker;"));
}

TEST_CASE("Shader builds periodic line: every event, its stages and the slow counts", "[shader-build-stats]") {
    Totals t;
    auto& g = t.events[static_cast<std::size_t>(Event::GraphicsSync)];
    g.count = 3;
    g.total_ns = 45'100'000;
    g.max_ns = 20'300'000;
    g.stage_ns = {1'000'000, 30'000'000, 10'000'000, 4'100'000, 0};
    auto& wait = t.events[static_cast<std::size_t>(Event::ComputeWait)];
    wait.count = 1;
    wait.total_ns = 60'000'000;
    wait.max_ns = 60'000'000;
    t.events[static_cast<std::size_t>(Event::GraphicsDriver)].count = 2;
    t.events[static_cast<std::size_t>(Event::GraphicsDriver)].total_ns = 9'000'000;
    t.events[static_cast<std::size_t>(Event::GraphicsDriver)].max_ns = 5'000'000;
    t.slow = 1;
    t.slow_lines = 7;
    t.slow_over_limit = 0;
    CHECK(FormatPeriodic(t) ==
          "Shader builds: graphics-sync 3 in 45.1 ms (max 20.3 ms; environment 1.0, translation 30.0, SPIR-V 10.0, "
          "module 4.1, driver 0.0 ms), graphics-worker 0 in 0.0 ms (max 0.0 ms; environment 0.0, translation 0.0, "
          "SPIR-V 0.0, module 0.0, driver 0.0 ms), compute 0 in 0.0 ms (max 0.0 ms; environment 0.0, translation 0.0, "
          "SPIR-V 0.0, module 0.0, driver 0.0 ms), new-program 0 in 0.0 ms (max 0.0 ms); driver compiles outside a "
          "build: graphics-driver 2 in 9.0 ms (max 5.0 ms), compute-driver 0 in 0.0 ms (max 0.0 ms); Vulkan worker "
          "waits: graphics-wait 0 in 0.0 ms (max 0.0 ms), compute-wait 1 in 60.0 ms (max 60.0 ms); slow (over 50 ms) "
          "1; slow lines this session 7, over the limit of 200 0");
}

TEST_CASE("Shader build scope: inert when off, measures its thread's stages when on, nests, and a driver compile "
          "inside it is its Driver stage",
          "[shader-build-stats]") {
    Counters c;
    {
        Scope off{false, Event::GraphicsSync};
        CHECK(current == nullptr);
        { StageTimer timer{Stage::Translation}; }
        CHECK_FALSE(off.Finish(c).has_value());
    }
    CHECK(At(c, Event::GraphicsSync).count.load() == 0);
    {
        Scope outer{true, Event::Compute};
        REQUIRE(current != nullptr);
        Build* const outer_build = current;
        outer.AddProgram(0x77);
        { StageTimer timer{Stage::Spirv}; }
        {
            Scope inner{true, Event::NewProgram};
            CHECK(current != outer_build);
            CHECK_FALSE(inner.Finish(c).has_value());
        }
        CHECK(current == outer_build);
        CHECK(outer_build->programs[0] == 0x77);
        CHECK(outer_build->num_programs == 1);
        // A driver compile inline (a translation worker, the load): a stage of this build, not an event.
        CHECK_FALSE(NoteDriver(c, Event::ComputeDriver, {}, 9).has_value());
        CHECK(StageOf(*outer_build, Stage::Driver) == 9);
        CHECK(StageOf(*outer_build, Stage::Translation) == 0);
        CHECK(StageOf(*outer_build, Stage::Environment) == 0);
        (void)outer.Finish(c);
        CHECK(current == nullptr);
    }
    CHECK(At(c, Event::Compute).count.load() == 1);
    CHECK(At(c, Event::Compute).stage_ns[static_cast<std::size_t>(Stage::Driver)].load() == 9);
    CHECK(At(c, Event::NewProgram).count.load() == 1);
    CHECK(At(c, Event::ComputeDriver).count.load() == 0);
    // Outside any build, the same compile is an event of its own.
    const std::array<std::uint64_t, 2> programs{0x1, 0};
    CHECK_FALSE(NoteDriver(c, Event::ComputeDriver, programs, 9).has_value());
    CHECK(At(c, Event::ComputeDriver).count.load() == 1);
    CHECK(At(c, Event::ComputeDriver).stage_ns[static_cast<std::size_t>(Stage::Driver)].load() == 9);
    // A scope left by an exception records nothing and gives the thread back.
    try {
        Scope thrown{true, Event::GraphicsSync};
        throw 1;
    } catch (int) {
    }
    CHECK(current == nullptr);
    CHECK(At(c, Event::GraphicsSync).count.load() == 0);
    // A load build swallows its inline driver compile: neither counted.
    {
        Scope load{true, Event::Load};
        CHECK_FALSE(NoteDriver(c, Event::GraphicsDriver, {}, 80 * Ms).has_value());
        CHECK_FALSE(load.Finish(c).has_value());
    }
    CHECK(At(c, Event::GraphicsDriver).count.load() == 0);
    CHECK(c.slow.load() == 0);
}

TEST_CASE("Shader build counters from many threads: exact totals, each slow line number once", "[shader-build-stats]") {
    Counters c;
    constexpr int Threads = 8;
    constexpr int PerThread = 100;
    std::vector<std::vector<std::string>> lines(Threads);
    std::vector<std::thread> threads;
    for (int k = 0; k < Threads; ++k) {
        threads.emplace_back([&c, &lines, k] {
            for (int i = 0; i < PerThread; ++i) {
                const bool slow = i % 2 == 0;
                if (auto line = NoteWait(c, Event::GraphicsWait, {}, slow ? 60 * Ms : Ms)) {
                    lines[static_cast<std::size_t>(k)].push_back(*line);
                }
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    const Totals t = Take(c);
    const auto& w = t.events[static_cast<std::size_t>(Event::GraphicsWait)];
    CHECK(w.count == Threads * PerThread);
    CHECK(w.total_ns == Threads * PerThread / 2 * (60 * Ms + Ms));
    CHECK(w.max_ns == 60 * Ms);
    CHECK(t.slow == Threads * PerThread / 2);
    CHECK(t.slow_lines == SlowLineLimit);
    CHECK(t.slow_over_limit == Threads * PerThread / 2 - SlowLineLimit);
    std::set<std::string> numbers;
    for (const auto& per_thread : lines) {
        for (const std::string& line : per_thread) {
            numbers.insert(line.substr(line.find("slow line ")));
        }
    }
    CHECK(numbers.size() == SlowLineLimit);
}

TEST_CASE("Pipeline waits: counted always, one per wait, from any thread", "[shader-build-stats]") {
    // desenho-tecnico-ui-temas.md 8.4 item 5: the frontend keeps the difference between two reads.
    const std::uint64_t before = PipelineWaits();
    NotePipelineWait();
    REQUIRE(PipelineWaits() == before + 1);
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([] {
            for (int i = 0; i < 1000; ++i) {
                NotePipelineWait();
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    REQUIRE(PipelineWaits() == before + 4001);
}

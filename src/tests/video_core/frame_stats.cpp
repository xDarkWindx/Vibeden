// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Tests of video_core/frame_stats.h (docs/frame-stats-design.md 8.9). T1..T27 follow that
// table. The clock, the mutex and the file system are injected, so every ordering and every error
// below is deterministic; the real mutex runs only in the stress test T20 (TSan).

#include <algorithm>
#include <atomic>
#include <cctype>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/frame_stats.h"

using namespace VideoCommon::FrameStats;

namespace {

using Clk = std::function<u64()>;
using TestHub = Hub<Clk>;

/// A clock that returns the programmed values in order (the last one repeats).
Clk ScriptClock(std::vector<u64> values) {
    auto state = std::make_shared<std::pair<std::vector<u64>, std::size_t>>(std::move(values), 0);
    return [state]() -> u64 {
        auto& [v, i] = *state;
        const u64 value = v[std::min(i, v.size() - 1)];
        ++i;
        return value;
    };
}

struct Run {
    std::vector<WindowResult> windows;  ///< Closed by Push
    std::optional<WindowResult> partial;
    u64 tail_us{};
    std::unique_ptr<Session> session;
    std::vector<PushStatus> statuses;
};

/// The 5 s window most cases were written for; the default of the option is 4 s (docs/ocarina-walk-design.md 21).
SessionConfig FiveSecondWindows(SessionConfig config = {}) {
    config.window_us = 5'000'000;
    return config;
}

/// Begin, one Push per stamp, End (which reads `end_stamp` from the clock when given).
Run RunStamps(const std::vector<u64>& stamps, std::optional<u64> end_stamp = std::nullopt,
              SessionConfig config = FiveSecondWindows()) {
    std::vector<u64> script = stamps;
    if (end_stamp) {
        script.push_back(*end_stamp);
    }
    TestHub hub{ScriptClock(script)};
    REQUIRE(hub.Begin(config) == BeginStatus::Ok);
    Run run;
    for (std::size_t i = 0; i < stamps.size(); ++i) {
        PushResult r = hub.Push();
        run.statuses.push_back(r.status);
        if (r.window) {
            run.windows.push_back(*r.window);
        }
    }
    EndResult e = hub.End();
    REQUIRE(e.ok);
    run.partial = e.partial;
    run.tail_us = e.tail_us;
    run.session = std::move(e.session);
    return run;
}

std::vector<u64> Steps(u64 count, u64 step) {
    std::vector<u64> v;
    for (u64 i = 0; i < count; ++i) {
        v.push_back(i * step);
    }
    return v;
}

std::vector<u64> Ramp(u64 from, u64 to, u64 unit) {
    std::vector<u64> v;
    for (u64 i = from; i <= to; ++i) {
        v.push_back(i * unit);
    }
    std::mt19937 rng{7};
    std::shuffle(v.begin(), v.end(), rng);
    return v;
}

// ---- the fake file system -----------------------------------------------------------------

struct FakeFs {
    std::map<std::string, std::string> files;
    std::map<int, std::string> open_files;
    std::vector<std::string> events;
    int next_handle{1};
    int open_calls{0};
    bool fail_open{false};
    bool close_fails{false};
    u64 byte_limit{~u64{0}};  ///< Bytes the file accepts in total
    u64 total_written{0};

    OpenResult OpenExclusive(const std::string& path) {
        ++open_calls;
        events.push_back("open " + path);
        OpenResult r;
        if (fail_open) {
            r.kind = OpenResult::Kind::Error;
            r.code = 13;
            r.text = "permission denied";
            return r;
        }
        if (files.count(path) != 0) {
            r.kind = OpenResult::Kind::Exists;
            return r;
        }
        files[path] = {};
        r.kind = OpenResult::Kind::Opened;
        r.handle = next_handle++;
        open_files[r.handle] = path;
        return r;
    }

    std::size_t Write(int handle, const char* data, std::size_t size) {
        const std::size_t room =
            static_cast<std::size_t>(std::min<u64>(size, byte_limit - total_written));
        files[open_files[handle]].append(data, room);
        total_written += room;
        return room;
    }

    bool Close(int, std::string& error) {
        events.push_back("close");
        if (close_fails) {
            error = "disk full";
            return false;
        }
        return true;
    }
};

std::vector<std::string> Lines(const std::string& text) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = text.find('\n', start);
        out.push_back(text.substr(start, end - start));
        start = end == std::string::npos ? text.size() : end + 1;
    }
    return out;
}

/// "1234.567" -> 1234567.
u64 ParseMs(const std::string& text) {
    const std::size_t dot = text.find('.');
    return std::stoull(text.substr(0, dot)) * 1000 + std::stoull(text.substr(dot + 1));
}

bool Contains(const std::string& text, const std::string& what) {
    return text.find(what) != std::string::npos;
}

std::string Lower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

/// The mutex of T16: remembers which thread owns it and counts the acquisitions.
struct OwnerMutex {
    void lock() {
        m.lock();
        owner = std::this_thread::get_id();
        ++acquisitions;
    }
    void unlock() {
        owner = {};
        m.unlock();
    }
    [[nodiscard]] bool OwnedByCaller() const {
        return owner == std::this_thread::get_id();
    }
    std::mutex m;
    std::thread::id owner{};
    int acquisitions{0};
};

CsvMeta Meta(u64 tail = 0) {
    return CsvMeta{"# test", tail};
}

} // namespace

// ---- T1..T8: statistics -------------------------------------------------------------------

TEST_CASE("T1 constant cadence", "[frame_stats]") {
    const Run run = RunStamps(Steps(301, 16667));
    REQUIRE(run.windows.size() == 1);
    const WindowResult& w = run.windows[0];
    CHECK(w.stats.n == 300);  // 299 * 16667 = 4 983 433 < 5e6 <= 300 * 16667 = 5 000 100
    CHECK(w.duration == 5'000'100);
    CHECK(w.stats.sum == w.duration);
    CHECK(w.stats.median == 16667);
    CHECK(w.stats.p99 == 16667);
    CHECK(w.stats.max == 16667);
    CHECK(w.stats.k == 3);
    CHECK(w.stats.over_2x == 0);
    CHECK_FALSE(run.partial.has_value());
}

TEST_CASE("T2 rank at n=101", "[frame_stats]") {
    const auto s = Summarize(Ramp(1, 101, 1000));
    REQUIRE(s);
    CHECK(s->n == 101);
    CHECK(RankP99(101) == 100);
    CHECK(s->p99 == 100'000);  // floor would give 99 000, an off-by-one index 101 000
    CHECK(s->k == 2);
    CHECK(s->sum_worst == 201'000);  // 101 000 + 100 000; k = 1 would give 101 000
    CHECK(s->median == 51'000);
    CHECK(s->max == 101'000);
}

TEST_CASE("T3 rank at n=301", "[frame_stats]") {
    const auto s = Summarize(Ramp(1, 301, 1000));
    REQUIRE(s);
    CHECK(RankP99(301) == 298);
    CHECK(s->p99 == 298'000);  // floor would give 297 000
    CHECK(s->k == 4);
    CHECK(s->sum_worst == 1'198'000);  // 301 + 300 + 299 + 298; k = 3 would give 900 000
}

TEST_CASE("T4 control at n=300 (does not tell floor from ceil)", "[frame_stats]") {
    const auto s = Summarize(Ramp(1, 300, 1000));
    REQUIRE(s);
    CHECK(RankP99(300) == 297);
    CHECK(s->p99 == 297'000);
    CHECK(s->k == 3);
}

TEST_CASE("T5 edges of n", "[frame_stats]") {
    const u64 ns[] = {1, 2, 50, 99, 100, 101};
    const u64 k[] = {1, 1, 1, 1, 1, 2};
    const u64 rank[] = {1, 2, 50, 99, 99, 100};
    const u64 median_index[] = {0, 1, 25, 49, 50, 50};
    for (int i = 0; i < 6; ++i) {
        INFO("n=" << ns[i]);
        const auto s = Summarize(Ramp(1, ns[i], 1000));
        REQUIRE(s);
        CHECK(s->k == k[i]);
        CHECK(RankP99(ns[i]) == rank[i]);
        CHECK(s->p99 == rank[i] * 1000);
        CHECK(s->median == (median_index[i] + 1) * 1000);
    }
    CHECK_FALSE(Summarize({}).has_value());
}

TEST_CASE("T6 exactly 2x the median does not count", "[frame_stats]") {
    const auto s = Summarize({10'000, 10'000, 10'000, 10'000, 20'000});
    REQUIRE(s);
    CHECK(s->median == 10'000);
    CHECK(s->limit_2x == 20'000);
    CHECK(s->over_2x == 0);
}

TEST_CASE("T7 2x plus one microsecond counts", "[frame_stats]") {
    const auto s = Summarize({10'000, 10'000, 10'000, 10'000, 20'001});
    REQUIRE(s);
    CHECK(s->over_2x == 1);
}

TEST_CASE("T8 upper median for even n", "[frame_stats]") {
    const auto s = Summarize({10'000, 10'000, 30'000, 30'000});
    REQUIRE(s);
    CHECK(s->median == 30'000);
    CHECK(s->limit_2x == 60'000);
    CHECK(s->over_2x == 0);
}

// ---- T9..T15: windows and the end of the session ------------------------------------------

TEST_CASE("T9 boundary at exactly 5 s", "[frame_stats]") {
    {
        const Run run = RunStamps({0, 1'000'000, 2'000'000, 3'000'000, 4'000'000, 5'000'000,
                                   6'000'000},
                                  6'500'000);
        REQUIRE(run.windows.size() == 1);
        CHECK(run.windows[0].stats.n == 5);
        CHECK(run.windows[0].duration == 5'000'000);
        REQUIRE(run.partial);
        CHECK(run.partial->stats.n == 1);
        CHECK(run.partial->duration == 1'000'000);
        CHECK(run.partial->partial);
        CHECK(run.tail_us == 500'000);
    }
    {
        const Run run = RunStamps({0, 4'999'999, 5'000'000});
        REQUIRE(run.windows.size() == 1);
        CHECK(run.windows[0].stats.n == 2);
        CHECK(run.windows[0].duration == 5'000'000);
        CHECK(run.windows[0].stats.max == 4'999'999);
    }
}

TEST_CASE("T9b the window is the session's: 4 s by default, with its boundary, and any other", "[frame_stats][frame_stats_work]") {
    // docs/ocarina-walk-design.md 21: the default window is 4 s; exactly 4 s closes it, one microsecond less does not.
    {
        const Run run = RunStamps({0, 3'999'999, 4'000'000}, std::nullopt, SessionConfig{});
        REQUIRE(run.windows.size() == 1);
        CHECK(run.windows[0].stats.n == 2);
        CHECK(run.windows[0].duration == 4'000'000);
        CHECK(run.session->WindowUs() == 4'000'000);
    }
    {
        const Run run = RunStamps({0, 3'999'999}, 3'999'999, SessionConfig{});
        CHECK(run.windows.empty());
        REQUIRE(run.partial);
        CHECK(run.partial->partial);
    }
    // Another window: 2 s closes two windows in 4.5 s of presents.
    {
        SessionConfig config;
        config.window_us = 2'000'000;
        const Run run = RunStamps({0, 1'000'000, 2'000'000, 3'000'000, 4'000'000, 4'500'000}, std::nullopt, config);
        REQUIRE(run.windows.size() == 2);
        CHECK(run.windows[0].duration == 2'000'000);
        CHECK(run.windows[1].duration == 2'000'000);
        CHECK(run.session->WindowUs() == 2'000'000);
    }
    // The option's value: inside 1 to 30 s it is the window; outside, the default and the caller says so.
    CHECK(ChooseWindow(4).window_us == 4'000'000);
    CHECK(ChooseWindow(4).in_range);
    CHECK(ChooseWindow(1).window_us == 1'000'000);
    CHECK(ChooseWindow(30).window_us == 30'000'000);
    CHECK_FALSE(ChooseWindow(0).in_range);
    CHECK(ChooseWindow(0).window_us == kDefaultWindowUs);
    CHECK_FALSE(ChooseWindow(31).in_range);
    CHECK(ChooseWindow(31).window_us == kDefaultWindowUs);
    CHECK(kDefaultWindowUs == 4'000'000);
}

TEST_CASE("T10 conservation and the CSV derives the same windows", "[frame_stats]") {
    std::vector<u64> stamps;
    u64 t = 1'000'000'000;  // an absolute clock far from 0
    u64 x = 12345;
    for (int i = 0; i < 1000; ++i) {
        x = (x * 6364136223846793005ULL + 1442695040888963407ULL);
        t += 1 + (x >> 33) % 40'000;
        stamps.push_back(t);
    }
    const Run run = RunStamps(stamps, t + 777);
    u64 intervals = 0;
    u64 duration = 0;
    std::vector<WindowResult> all = run.windows;
    if (run.partial) {
        all.push_back(*run.partial);
    }
    for (const WindowResult& w : all) {
        intervals += w.stats.n;
        duration += w.duration;
    }
    CHECK(intervals == 999);
    CHECK(duration == stamps.back() - stamps.front());
    CHECK(run.tail_us == 777);

    // The windows recomputed from the CSV rows are identical to the ones of the log.
    FakeFs fs;
    const CsvResult csv = WriteCsvExclusive(fs, "d", "n", *run.session, Meta(run.tail_us));
    REQUIRE(csv.ok);
    std::vector<u64> from_csv;
    u64 sum_frametimes = 0;
    for (const std::string& line : Lines(fs.files[csv.path])) {
        if (line.empty() || line[0] == '#' || line[0] == 't') {
            continue;
        }
        const std::size_t comma = line.find(',');
        from_csv.push_back(ParseMs(line.substr(0, comma)));
        if (comma + 1 < line.size()) {
            sum_frametimes += ParseMs(line.substr(comma + 1));
        }
    }
    REQUIRE(from_csv.size() == 1000);
    CHECK(sum_frametimes == stamps.back() - stamps.front());
    const Run again = RunStamps(from_csv, from_csv.back() + 777);
    CHECK(again.windows == run.windows);
    CHECK(again.partial == run.partial);
}

TEST_CASE("T11 a gap is one long window with its real duration", "[frame_stats]") {
    const Run run = RunStamps({0, 16'667, 12'016'667});
    REQUIRE(run.windows.size() == 1);
    CHECK(run.windows[0].stats.n == 2);
    CHECK(run.windows[0].duration == 12'016'667);
    CHECK(Contains(FormatWindowLine(run.windows[0]), "0.2 FPS"));  // 2e6 / 12 016 667, not over 5 s
}

TEST_CASE("T12 a pause above the u32 limit", "[frame_stats]") {
    const Run run = RunStamps({0, 16'667, 5'000'016'667});
    REQUIRE(run.windows.size() == 1);
    CHECK(run.windows[0].stats.max == 5'000'000'000ULL);  // 705 032 704 if it were cut to 32 bits
    FakeFs fs;
    const CsvResult csv = WriteCsvExclusive(fs, "d", "n", *run.session, Meta());
    REQUIRE(csv.ok);
    CHECK(Contains(fs.files[csv.path], "5000016.667,5000000.000\n"));
}

TEST_CASE("T13 equal stamps: every derived value is defined", "[frame_stats]") {
    const Run run = RunStamps({100, 100, 100}, 100);
    CHECK(run.windows.empty());
    REQUIRE(run.partial);
    const Summary& s = run.partial->stats;
    CHECK(s.n == 2);
    CHECK(run.partial->duration == 0);
    CHECK(s.sum == 0);
    CHECK(s.median == 0);
    CHECK(s.p99 == 0);
    CHECK(s.max == 0);
    CHECK(s.over_2x == 0);
    CHECK(run.tail_us == 0);
    const std::string line = FormatWindowLine(*run.partial);
    CHECK(Contains(line, "FPS n/d"));
    CHECK(Contains(line, "1% low n/d"));
    CHECK_FALSE(Contains(Lower(line), "inf"));
    CHECK_FALSE(Contains(Lower(line), "nan"));
}

TEST_CASE("T14 a clock that goes backwards is rejected and counted", "[frame_stats]") {
    TestHub hub{ScriptClock({100, 50})};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    CHECK(hub.Push().status == PushStatus::Accepted);
    CHECK(hub.Push().status == PushStatus::Regressed);
    const auto snap = hub.ActiveSnapshot();
    REQUIRE(snap);
    CHECK(snap->regressions == 1);
    CHECK(snap->samples.size() == 1);
}

TEST_CASE("T15 the end invents no interval", "[frame_stats]") {
    {
        const Run run = RunStamps({0, 1'000'000, 2'000'000}, 2'700'000);
        REQUIRE(run.partial);
        CHECK(run.partial->stats.n == 2);
        CHECK(run.partial->duration == 2'000'000);
        CHECK(run.tail_us == 700'000);
        CHECK(run.session->Log().Size() == 3);
    }
    {
        const Run run = RunStamps({500}, 900);
        CHECK_FALSE(run.partial.has_value());
        CHECK(run.tail_us == 400);
    }
    {
        const Run run = RunStamps({}, 900);
        CHECK_FALSE(run.partial.has_value());
        CHECK(run.tail_us == 0);
    }
}

// ---- T16..T20: the exclusion and the lifecycle --------------------------------------------

TEST_CASE("T16 the clock is read under the mutex; every call takes it once", "[frame_stats]") {
    std::vector<bool> owned;
    u64 now = 0;
    OwnerMutex* mutex = nullptr;
    Hub<Clk, OwnerMutex> hub{[&]() -> u64 {
        owned.push_back(mutex->OwnedByCaller());
        return now += 1000;
    }};
    mutex = &hub.MutexForTest();

    int before = mutex->acquisitions;
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    CHECK(mutex->acquisitions == before + 1);
    before = mutex->acquisitions;
    (void)hub.Push();
    CHECK(mutex->acquisitions == before + 1);
    before = mutex->acquisitions;
    hub.Skip(SkipReason::WindowHidden);
    CHECK(mutex->acquisitions == before + 1);
    before = mutex->acquisitions;
    const EndResult e = hub.End();
    CHECK(mutex->acquisitions == before + 1);
    REQUIRE(e.ok);

    REQUIRE(owned.size() == 2);  // Push and End read the clock
    CHECK(owned[0]);
    CHECK(owned[1]);
}

TEST_CASE("T17 a late call reaches only its own Hub", "[frame_stats]") {
    TestHub a{ScriptClock({10, 20, 30, 40, 50, 60})};
    TestHub b{ScriptClock({1000, 1010, 1020})};
    REQUIRE(a.Begin({1}) == BeginStatus::Ok);
    for (int i = 0; i < 3; ++i) {
        CHECK(a.Push().status == PushStatus::Accepted);
    }
    const EndResult end_a = a.End();  // reads the clock: 40
    REQUIRE(end_a.ok);
    CHECK(a.Push().status == PushStatus::Late);  // after the end of A
    CHECK(a.Counters().late_calls == 1);
    CHECK(end_a.session->Log().Size() == 3);

    REQUIRE(b.Begin({2}) == BeginStatus::Ok);
    CHECK(b.Push().status == PushStatus::Accepted);
    const auto before = b.ActiveSnapshot();
    REQUIRE(before);

    CHECK(a.Push().status == PushStatus::Late);  // after the start of B
    CHECK(a.Counters().late_calls == 2);
    const auto after = b.ActiveSnapshot();
    REQUIRE(after);
    CHECK(*after == *before);
    CHECK(b.Counters().late_calls == 0);
    CHECK(end_a.session->Log().Size() == 3);
}

TEST_CASE("T18 two instances, the same script, the same result", "[frame_stats]") {
    const auto script = [](TestHub& hub) {
        SessionConfig config{7, 4, 100, 5'000'000};
        REQUIRE(hub.Begin(config) == BeginStatus::Ok);
        hub.Skip(SkipReason::NoSwapchainFormat);
        hub.Skip(SkipReason::WindowHidden);
        hub.Skip(SkipReason::WindowHidden);
        for (int i = 0; i < 250; ++i) {
            (void)hub.Push();
        }
        return hub.End();
    };
    std::vector<u64> stamps;
    for (u64 i = 0; i < 251; ++i) {
        stamps.push_back(2'000'000 + i * 30'000);
    }
    TestHub a{ScriptClock(stamps)};
    TestHub b{ScriptClock(stamps)};
    EndResult ea = script(a);
    EndResult eb = script(b);
    REQUIRE((ea.ok && eb.ok));
    CHECK(ea.session->Snapshot() == eb.session->Snapshot());
    CHECK(ea.session->Log().Dropped() == 150);
    CHECK(ea.session->Number() == 7);
}

TEST_CASE("T19 lifecycle", "[frame_stats]") {
    TestHub hub{ScriptClock({10, 20, 30, 40})};
    CHECK(hub.Push().status == PushStatus::BeforeStart);
    CHECK(hub.Counters().before_start == 1);
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    CHECK(hub.Push().status == PushStatus::Accepted);
    const auto live = hub.ActiveSnapshot();
    CHECK(hub.Begin(FiveSecondWindows()) == BeginStatus::AlreadyActive);
    REQUIRE(hub.ActiveSnapshot());
    CHECK(*hub.ActiveSnapshot() == *live);
    CHECK(hub.Push().status == PushStatus::Accepted);  // still accepting
    REQUIRE(hub.End().ok);
    CHECK(hub.Begin(FiveSecondWindows()) == BeginStatus::Closed);
    CHECK(hub.State() == HubState::Closed);
    CHECK_FALSE(hub.End().ok);
}

TEST_CASE("T20 stress with the real mutex (invariants, not a schedule)", "[frame_stats]") {
    constexpr int kThreadsA = 4;
    constexpr int kPerThread = 10'000;
    std::atomic<u64> counter_a{0};
    std::atomic<u64> counter_b{0};
    Hub<Clk> a{[&]() -> u64 { return ++counter_a; }};
    Hub<Clk> b{[&]() -> u64 { return ++counter_b; }};
    REQUIRE(a.Begin({1, 1024, kMaxSamples}) == BeginStatus::Ok);
    REQUIRE(b.Begin({2, 1024, kMaxSamples}) == BeginStatus::Ok);

    std::atomic<int> started{0};
    std::atomic<int> a_calls{0};
    std::vector<std::thread> threads;
    std::atomic<u64> accepted_a{0}, rejected_a{0}, accepted_b{0};
    for (int t = 0; t < kThreadsA; ++t) {
        threads.emplace_back([&] {
            ++started;
            for (int i = 0; i < kPerThread; ++i) {
                const PushStatus s = a.Push().status;
                ++a_calls;
                if (s == PushStatus::Accepted) {
                    ++accepted_a;
                } else {
                    ++rejected_a;
                }
            }
        });
    }
    for (int t = 0; t < 2; ++t) {
        threads.emplace_back([&] {
            for (int i = 0; i < kPerThread; ++i) {
                if (b.Push().status == PushStatus::Accepted) {
                    ++accepted_b;
                }
            }
        });
    }
    while (a_calls.load() < kThreadsA * kPerThread / 2) {
        std::this_thread::yield();
    }
    EndResult end_a = a.End();  // in the middle of the run
    for (std::thread& th : threads) {
        th.join();
    }
    REQUIRE(end_a.ok);

    const HubCounters ca = a.Counters();
    CHECK(accepted_a.load() + ca.late_calls + ca.before_start == u64{kThreadsA} * kPerThread);
    CHECK(accepted_a.load() == end_a.session->Log().Size());
    u64 previous = 0;
    bool increasing = true;
    for (u64 i = 0; i < end_a.session->Log().Size(); ++i) {
        const u64 t = end_a.session->Log().At(i);
        increasing = increasing && (i == 0 || t > previous);
        previous = t;
    }
    CHECK(increasing);
    // B was never touched by the end of A.
    CHECK(accepted_b.load() == u64{2} * kPerThread);
    CHECK(b.Counters().late_calls == 0);
    CHECK(b.ActiveSnapshot()->samples.size() == u64{2} * kPerThread);
}

// ---- T21..T23: storage and names ----------------------------------------------------------

TEST_CASE("T21 the cap counts what it drops; the windows do not notice", "[frame_stats]") {
    const std::vector<u64> stamps = Steps(250, 10'000);
    const Run capped = RunStamps(stamps, std::nullopt, SessionConfig{1, 7, 100, 5'000'000});
    const Run free = RunStamps(stamps, std::nullopt, SessionConfig{1, 7, kMaxSamples, 5'000'000});
    CHECK(capped.session->Log().Size() == 100);
    CHECK(capped.session->Log().Dropped() == 150);
    CHECK(capped.windows == free.windows);
    CHECK(capped.partial == free.partial);

    FakeFs fs;
    const CsvResult csv = WriteCsvExclusive(fs, "d", "n", *capped.session, Meta());
    REQUIRE(csv.ok);
    const std::string& text = fs.files[csv.path];
    CHECK(Contains(text, "# descartados=150 a_partir_de_t_ms=1000.000\n"));
    u64 rows = 0;
    for (const std::string& line : Lines(text)) {
        if (!line.empty() && line[0] != '#' && line[0] != 't') {
            ++rows;
        }
    }
    CHECK(rows == 100);
    CHECK(csv.lines == 100);
}

TEST_CASE("T22 blocks and the first one pre-allocated", "[frame_stats]") {
    {
        FrameLog log{4, 1000};
        CHECK(log.AllocatedBlocks() == 1);
        CHECK(log.Size() == 0);
        for (u64 i = 0; i < 4; ++i) {
            log.Append(i);
        }
        CHECK(log.AllocatedBlocks() == 1);
        log.Append(4);
        CHECK(log.AllocatedBlocks() == 2);
        for (u64 i = 0; i < 5; ++i) {
            CHECK(log.At(i) == i);
        }
    }
    {
        std::vector<u64> stamps;
        for (u64 i = 0; i < 70'000; ++i) {
            stamps.push_back(i * 3);
        }
        TestHub hub{ScriptClock(stamps)};
        REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
        const auto fresh = hub.ActiveSnapshot();
        REQUIRE(fresh);
        CHECK(fresh->allocated_blocks == 1);  // before any sample
        CHECK(fresh->samples.empty());
        for (std::size_t i = 0; i < stamps.size(); ++i) {
            (void)hub.Push();
            if (i == 0) {
                CHECK(hub.ActiveSnapshot()->allocated_blocks == 1);  // the first Push allocates nothing
            }
        }
        const auto snap = hub.ActiveSnapshot();
        CHECK(snap->allocated_blocks == 2);
        REQUIRE(snap->samples.size() == 70'000);
        bool ordered = true;
        for (u64 i = 0; i < snap->samples.size(); ++i) {
            ordered = ordered && snap->samples[i] == i * 3;
        }
        CHECK(ordered);
    }
}

TEST_CASE("T23 file name", "[frame_stats]") {
    CHECK(SanitizeTitle("Fire/Emblem: \"Weave\"?<>|*\\") == "Fire_Emblem_ _Weave_______");
    CHECK(SanitizeTitle(std::string("a\x01" "b\x7f" "c")) == "a_b_c");
    bool empty = false;
    CHECK(SanitizeTitle("", &empty) == "semtitulo");
    CHECK(empty);
    // 47 ASCII bytes and then a 3-byte UTF-8 sequence (U+20AC): cutting at 48 would split it.
    const std::string long_title = std::string(47, 'x') + "\xE2\x82\xAC" + "tail";
    const std::string cut = SanitizeTitle(long_title);
    CHECK(cut.size() <= kTitleBytes);
    CHECK(cut == std::string(47, 'x'));
    const std::string ok_cut = SanitizeTitle(std::string(100, 'y'));
    CHECK(ok_cut.size() == kTitleBytes);
    CHECK(CsvBaseName("2026-11-07-10-30", "Game", 0x04007EF01F8AE000ULL, 3) ==
          "frametimes_2026-11-07-10-30_Game_04007EF01F8AE000_s3");
    CHECK(CsvBaseName("d", "Game", 5, 1) == CsvBaseName("d", "Game", 5, 1));
}

// ---- T24..T26: the CSV file ---------------------------------------------------------------

TEST_CASE("T24 a name collision never truncates", "[frame_stats]") {
    const Run run = RunStamps(Steps(10, 1000));
    FakeFs fs;
    fs.files["d/n.csv"] = "SENTINEL";
    CsvResult r = WriteCsvExclusive(fs, "d", "n", *run.session, Meta());
    REQUIRE(r.ok);
    CHECK(r.path == "d/n-2.csv");
    CHECK(fs.files["d/n.csv"] == "SENTINEL");

    fs.files["d/n-2.csv"] = "SENTINEL2";
    r = WriteCsvExclusive(fs, "d", "n", *run.session, Meta());
    REQUIRE(r.ok);
    CHECK(r.path == "d/n-3.csv");
    CHECK(fs.files["d/n.csv"] == "SENTINEL");
    CHECK(fs.files["d/n-2.csv"] == "SENTINEL2");

    FakeFs full;
    full.files["d/n.csv"] = "S";
    for (int i = 2; i <= kMaxNameSuffix; ++i) {
        full.files["d/n-" + std::to_string(i) + ".csv"] = "S";
    }
    const CsvResult none = WriteCsvExclusive(full, "d", "n", *run.session, Meta());
    CHECK_FALSE(none.ok);
    CHECK(none.attempts == kMaxNameSuffix);
    CHECK(Contains(none.error, "d/n.csv"));
    CHECK(full.files["d/n.csv"] == "S");
}

TEST_CASE("T25 any other open error is reported at once, with the path", "[frame_stats]") {
    const Run run = RunStamps(Steps(10, 1000));
    FakeFs fs;
    fs.fail_open = true;
    const CsvResult r = WriteCsvExclusive(fs, "d", "n", *run.session, Meta());
    CHECK_FALSE(r.ok);
    CHECK(r.attempts == 1);  // no other name is tried
    CHECK(fs.open_calls == 1);
    CHECK(Contains(r.error, "d/n.csv"));
    CHECK(Contains(r.error, "permission denied"));
    CHECK(Contains(FormatSessionLine(*run.session, 0, 0, r), "csv=ERRO"));
}

TEST_CASE("T26a a short write is an error without the footer", "[frame_stats]") {
    const Run run = RunStamps(Steps(300, 1000));
    FakeFs fs;
    fs.byte_limit = 1000;
    const CsvResult r = WriteCsvExclusive(fs, "d", "n", *run.session, Meta());
    CHECK_FALSE(r.ok);
    CHECK(Contains(r.error, "d/n.csv"));
    CHECK(r.bytes_written == 1000);
    CHECK(r.bytes_expected > r.bytes_written);
    CHECK_FALSE(Contains(fs.files["d/n.csv"], "# fim"));
    CHECK(Contains(FormatSessionLine(*run.session, 0, 0, r), "csv=ERRO"));
}

TEST_CASE("T26b every byte written, the footer included, and the close fails", "[frame_stats]") {
    const Run run = RunStamps(Steps(300, 1000));
    FakeFs fs;
    fs.close_fails = true;
    const CsvResult r = WriteCsvExclusive(fs, "d", "n", *run.session, Meta());
    CHECK_FALSE(r.ok);
    CHECK(r.bytes_written == r.bytes_expected);
    CHECK(Contains(r.error, "d/n.csv"));
    CHECK(Contains(r.error, "disk full"));
    CHECK(Contains(fs.files["d/n.csv"], "# fim linhas=300"));  // the footer stays
    CHECK(fs.files.count("d/n.csv") == 1);                      // the file is not removed
    const std::string line = FormatSessionLine(*run.session, 0, 0, r);
    CHECK(Contains(line, "csv=ERRO"));
    CHECK_FALSE(Contains(line, "csv=OK"));
}

TEST_CASE("T26c csv=OK only after a successful close", "[frame_stats]") {
    const Run run = RunStamps(Steps(300, 1000));
    FakeFs fs;
    const CsvResult r = WriteCsvExclusive(fs, "d", "n", *run.session, Meta(250));
    REQUIRE(r.ok);
    REQUIRE(fs.events.size() == 2);
    CHECK(fs.events[0] == "open d/n.csv");
    CHECK(fs.events[1] == "close");
    const std::string& text = fs.files["d/n.csv"];
    CHECK(Contains(text, "# fim linhas=300 descartados=0 cauda_sem_amostra_ms=0.250 sem_formato=0 janela_oculta=0\n"));
    const std::string line = FormatSessionLine(*run.session, 1, 250, r);
    CHECK(Contains(line, "csv=OK d/n.csv linhas=300"));
    // The first row has no frametime; the second has 1.000 ms.
    CHECK(Contains(text, "t_ms,frametime_ms\n0.000,\n1.000,1.000\n"));
}

TEST_CASE("T27 early-exit counters are separate, and per Hub", "[frame_stats]") {
    TestHub hub{ScriptClock({1, 2})};
    hub.Skip(SkipReason::NoSwapchainFormat);
    hub.Skip(SkipReason::NoSwapchainFormat);
    hub.Skip(SkipReason::WindowHidden);
    hub.Skip(SkipReason::WindowHidden);
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    for (int i = 0; i < 3; ++i) {
        hub.Skip(SkipReason::NoSwapchainFormat);
    }
    for (int i = 0; i < 5; ++i) {
        hub.Skip(SkipReason::WindowHidden);
    }
    const auto snap = hub.ActiveSnapshot();
    REQUIRE(snap);
    CHECK(snap->skipped[0] == 3);
    CHECK(snap->skipped[1] == 5);
    REQUIRE(hub.End().ok);
    hub.Skip(SkipReason::NoSwapchainFormat);
    hub.Skip(SkipReason::NoSwapchainFormat);
    hub.Skip(SkipReason::WindowHidden);
    hub.Skip(SkipReason::WindowHidden);
    const HubCounters c = hub.Counters();
    CHECK(c.skipped_before_start[0] == 2);
    CHECK(c.skipped_before_start[1] == 2);
    CHECK(c.skipped_late[0] == 2);
    CHECK(c.skipped_late[1] == 2);
}

// ---------------------------------------------------------------------------------------------
// D2 (docs/ocarina-walk-design.md 12): the work between presents.
// ---------------------------------------------------------------------------------------------

namespace {
WorkTally Tally(std::initializer_list<std::pair<WorkKind, u64>> events) {
    WorkTally t;
    for (const auto& [kind, us] : events) {
        t.Add(kind, us);
    }
    return t;
}

WorkTally SumPeriods(const std::vector<WorkPeriod>& periods) {
    WorkTally sum;
    for (const WorkPeriod& p : periods) {
        sum.AddAll(p.totals);
        if (p.before_first_present) {
            sum.AddAll(*p.before_first_present);
        }
    }
    return sum;
}
} // namespace

TEST_CASE("W1 conservation: the periods and the end add up to what came in", "[frame_stats][frame_stats_work]") {
    // Presents 16.6 ms apart for 12 s: two windows close on the way, End reads the rest.
    std::vector<u64> script;
    for (u64 t = 0; t <= 12'000'000; t += 16'600) {
        script.push_back(1'000'000 + t);
    }
    const u64 presents = script.size();
    script.push_back(1'000'000 + 12'010'000); // End
    TestHub hub{ScriptClock(script)};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    std::mt19937 rng(11);
    WorkTally entered;
    std::vector<WorkPeriod> periods;
    hub.NoteWork(WorkKind::PipelineBuilt, 7); // before the first present: apart from every period's totals
    entered.Add(WorkKind::PipelineBuilt, 7);
    for (u64 i = 0; i < presents; ++i) {
        PushResult r = hub.Push();
        REQUIRE(r.status == PushStatus::Accepted);
        if (r.work) {
            CHECK(r.window.has_value());
            periods.push_back(*r.work);
        }
        for (u32 n = rng() % 4; n > 0; --n) {
            const auto kind = static_cast<WorkKind>(rng() % kWorkKinds);
            const u64 us = rng() % 5000;
            hub.NoteWork(kind, us);
            entered.Add(kind, us);
        }
    }
    EndResult end = hub.End();
    REQUIRE(end.work.has_value());
    CHECK(end.work->partial);
    periods.push_back(*end.work);
    CHECK(periods.size() == 3);
    CHECK(SumPeriods(periods) == entered);
    // The periods follow one another without a gap.
    for (std::size_t i = 1; i < periods.size(); ++i) {
        CHECK(periods[i].start_t_us == periods[i - 1].end_t_us);
    }
    // Every closed interval is in exactly one period; the open one is not an interval.
    u64 intervals = 0;
    for (const WorkPeriod& p : periods) {
        intervals += p.intervals;
    }
    CHECK(intervals == presents - 1);
}

TEST_CASE("W2 a refused build outside the worst interval is in the totals", "[frame_stats][frame_stats_work]") {
    // Intervals of 10, 80 and 10 ms; the refusal ends in the last one, the worst is the 80 ms one.
    TestHub hub{ScriptClock({0, 10'000, 90'000, 100'000, 100'500})};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    (void)hub.Push();
    (void)hub.Push();
    hub.NoteWork(WorkKind::PipelineBuilt, 30'000);
    (void)hub.Push(); // closes the 80 ms interval with the build in it
    hub.NoteWork(WorkKind::PipelineRefused, 4'000);
    (void)hub.Push();
    const std::optional<WorkPeriod> p = hub.ReadWork();
    REQUIRE(p.has_value());
    REQUIRE(p->worst.has_value());
    CHECK(p->worst->duration_us == 80'000);
    CHECK(p->worst->work == Tally({{WorkKind::PipelineBuilt, 30'000}}));
    CHECK(p->totals == Tally({{WorkKind::PipelineBuilt, 30'000}, {WorkKind::PipelineRefused, 4'000}}));
    CHECK(p->intervals == 3);
    CHECK(p->over[0] == 1); // > 40 ms
    CHECK(p->over[1] == 1); // > 50 ms
    CHECK(p->over[2] == 0); // > 100 ms
}

TEST_CASE("W3 an event that crosses a present counts in the interval it ends in", "[frame_stats][frame_stats_work]") {
    // The upload began before the present at 20 ms and ends after it: it is noted after the Push.
    TestHub hub{ScriptClock({0, 20'000, 70'000, 71'000})};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    (void)hub.Push();
    (void)hub.Push();                         // closes 0..20 ms with nothing in it
    hub.NoteWork(WorkKind::ImageUpload, 25'000);
    (void)hub.Push();                         // closes 20..70 ms with the upload
    const auto p = hub.ReadWork();
    REQUIRE(p.has_value());
    REQUIRE(p->worst.has_value());
    CHECK(p->worst->duration_us == 50'000);
    CHECK(p->worst->work == Tally({{WorkKind::ImageUpload, 25'000}}));
}

TEST_CASE("W4 exactly 40, 50 and 100 ms are not drops; one microsecond more is", "[frame_stats][frame_stats_work]") {
    TestHub hub{ScriptClock({0, 40'000, 80'001, 130'001, 180'002, 280'002, 380'003, 400'000})};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    for (int i = 0; i < 7; ++i) {
        (void)hub.Push();
    }
    const auto p = hub.ReadWork();
    REQUIRE(p.has_value());
    CHECK(p->intervals == 6);
    // Intervals: 40'000, 40'001, 50'000, 50'001, 100'000, 100'001.
    CHECK(p->over[0] == 5); // above 40: all but the first
    CHECK(p->over[1] == 3); // above 50: 50'001, 100'000, 100'001
    CHECK(p->over[2] == 1); // above 100: 100'001
}

TEST_CASE("W5 reading twice does not count twice", "[frame_stats][frame_stats_work]") {
    TestHub hub{ScriptClock({0, 16'000, 17'000, 18'000})};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    (void)hub.Push();
    hub.NoteWork(WorkKind::PipelineQueued, 300);
    (void)hub.Push();
    const auto first = hub.ReadWork();
    const auto second = hub.ReadWork();
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(first->totals == Tally({{WorkKind::PipelineQueued, 300}}));
    CHECK(first->worst.has_value());
    CHECK(second->totals == WorkTally{});
    CHECK_FALSE(second->worst.has_value());
    CHECK(second->intervals == 0);
    CHECK(second->start_t_us == first->end_t_us);
}

TEST_CASE("W6 the end without a next present: the open interval apart, not an interval", "[frame_stats][frame_stats_work]") {
    TestHub hub{ScriptClock({0, 16'000, 30'000})};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    (void)hub.Push();
    hub.NoteWork(WorkKind::PipelineBuilt, 100);
    (void)hub.Push();
    hub.NoteWork(WorkKind::PipelineRefused, 200); // no present after it
    EndResult end = hub.End();
    REQUIRE(end.work.has_value());
    CHECK(end.work->partial);
    CHECK(end.work->intervals == 1);
    REQUIRE(end.work->open_partial.has_value());
    CHECK(*end.work->open_partial == Tally({{WorkKind::PipelineRefused, 200}}));
    CHECK(end.work->totals == Tally({{WorkKind::PipelineBuilt, 100}, {WorkKind::PipelineRefused, 200}}));
    REQUIRE(end.work->worst.has_value());
    CHECK(end.work->worst->work == Tally({{WorkKind::PipelineBuilt, 100}}));
    CHECK(end.work->timed);
    CHECK(end.work->end_t_us == 30'000);
}

TEST_CASE("W7 work before Begin and after End is rejected and counted", "[frame_stats][frame_stats_work]") {
    TestHub hub{ScriptClock({0, 10'000})};
    hub.NoteWork(WorkKind::ImageUpload, 5);
    hub.NoteRefusal("x", 1);
    CHECK_FALSE(hub.ReadWork().has_value());
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    (void)hub.Push();
    EndResult end = hub.End();
    REQUIRE(end.work.has_value());
    CHECK(end.work->totals == WorkTally{}); // the early calls did not leak in
    CHECK(end.session->Refusals().entries.empty());
    hub.NoteWork(WorkKind::ImageUpload, 5);
    CHECK_FALSE(hub.ReadWork().has_value());
    const HubCounters c = hub.Counters();
    CHECK(c.work_before_start == 2);
    CHECK(c.work_late == 1);
    CHECK(c.Any());
}

TEST_CASE("W8 a new session starts with nothing", "[frame_stats][frame_stats_work]") {
    // A closed Hub is terminal; the next game's GPU has its own.
    TestHub first{ScriptClock({0, 16'000, 17'000})};
    REQUIRE(first.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    (void)first.Push();
    first.NoteWork(WorkKind::PipelineBuilt, 900);
    first.NoteRefusal("a", 1);
    (void)first.Push();
    (void)first.End();
    CHECK(first.Begin(FiveSecondWindows()) == BeginStatus::Closed);
    TestHub second{ScriptClock({100, 200})};
    REQUIRE(second.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    (void)second.Push();
    EndResult end = second.End();
    REQUIRE(end.work.has_value());
    CHECK(end.work->totals == WorkTally{});
    CHECK_FALSE(end.work->worst.has_value());
    CHECK(end.session->Refusals().entries.empty());
}

TEST_CASE("W9 the worst interval is the longest closed one, with its own work", "[frame_stats][frame_stats_work]") {
    TestHub hub{ScriptClock({0, 30'000, 60'000, 90'000, 91'000})};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    (void)hub.Push();
    hub.NoteWork(WorkKind::ImageUpload, 1);
    (void)hub.Push(); // 30 ms, first
    hub.NoteWork(WorkKind::ImageUpload, 2);
    (void)hub.Push(); // 30 ms again: a tie keeps the first
    hub.NoteWork(WorkKind::ImageUpload, 3);
    (void)hub.Push(); // 30 ms
    const auto p = hub.ReadWork();
    REQUIRE(p.has_value());
    REQUIRE(p->worst.has_value());
    CHECK(p->worst->work == Tally({{WorkKind::ImageUpload, 1}}));
}

TEST_CASE("W10 refusals by class of message, with the distinct program combinations", "[frame_stats][frame_stats_work]") {
    CHECK(RefusalClass("Invalid opcode 0x1f2e at 1234") == "Invalid opcode # at #");
    CHECK(RefusalClass("NotImplemented: ATTR 0xABCdef9 in stage 4") == "NotImplemented: ATTR # in stage #");
    CHECK(RefusalClass("x0 y12z") == "x# y#z");
    CHECK(RefusalClass("") == "");
    TestHub hub{ScriptClock({0, 1'000})};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    hub.NoteRefusal("a #", 10);
    hub.NoteRefusal("b", 20);
    hub.NoteRefusal("a #", 11);
    hub.NoteRefusal("a #", 10);
    EndResult end = hub.End();
    const auto& entries = end.session->Refusals().entries;
    REQUIRE(entries.size() == 2);
    CHECK(entries[0].message_class == "a #");
    CHECK(entries[0].count == 3);
    CHECK(entries[0].combinations == std::vector<u64>{10, 11});
    CHECK(entries[1].message_class == "b");
    CHECK(entries[1].count == 1);
}

TEST_CASE("W11 NoteWork from other threads against presents and reads (real mutex)", "[frame_stats][frame_stats_work]") {
    std::atomic<u64> now{0};
    Hub<std::function<u64()>, std::mutex> hub{[&now] { return now.fetch_add(1'000) + 1'000; }};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    constexpr int kThreads = 3;
    constexpr int kEach = 4000;
    std::atomic<bool> go{false};
    std::vector<std::thread> workers;
    for (int t = 0; t < kThreads; ++t) {
        workers.emplace_back([&hub, &go, t] {
            while (!go.load()) {
            }
            for (int i = 0; i < kEach; ++i) {
                hub.NoteWork(static_cast<WorkKind>((i + t) % kWorkKinds), 1);
            }
        });
    }
    std::vector<WorkPeriod> periods;
    go.store(true);
    for (int i = 0; i < 3000; ++i) {
        PushResult r = hub.Push();
        if (r.work) {
            periods.push_back(*r.work);
        }
        if (i % 97 == 0) {
            if (auto p = hub.ReadWork()) {
                periods.push_back(*p);
            }
        }
    }
    for (auto& w : workers) {
        w.join();
    }
    EndResult end = hub.End();
    REQUIRE(end.work.has_value());
    periods.push_back(*end.work);
    const WorkTally sum = SumPeriods(periods);
    u64 total = 0;
    for (int k = 0; k < kWorkKinds; ++k) {
        CHECK(sum.count[k] == sum.us[k]);
        total += sum.count[k];
    }
    CHECK(total == u64{kThreads} * kEach);
}

TEST_CASE("W12 work before the first present is in no interval and apart from the first period", "[frame_stats][frame_stats_work]") {
    // Walk-B5: it is reported apart (before_first_present), not in the totals of the period that starts at that present.
    TestHub hub{ScriptClock({0, 16'000, 17'000})};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    hub.NoteWork(WorkKind::PipelineBuilt, 500); // the loading screen, before any present
    (void)hub.Push();
    (void)hub.Push();                           // the first interval: nothing ended in it
    const auto p = hub.ReadWork();
    REQUIRE(p.has_value());
    REQUIRE(p->worst.has_value());
    CHECK(p->worst->work == WorkTally{});
    CHECK(p->totals == WorkTally{});
    REQUIRE(p->before_first_present.has_value());
    CHECK(*p->before_first_present == Tally({{WorkKind::PipelineBuilt, 500}}));
    // Reported once: the next read has none.
    const auto next = hub.ReadWork();
    REQUIRE(next.has_value());
    CHECK_FALSE(next->before_first_present.has_value());
}

TEST_CASE("W13 the report line publishes the period's limits on the CSV's time base", "[frame_stats][frame_stats_work]") {
    // Walk-B5. The first present at 1 s of the clock is t = 0, as the CSV's t_ms. 5 ms of work before it.
    std::vector<u64> script;
    for (u64 i = 0; i <= 320; ++i) {
        script.push_back(1'000'000 + i * 16'000); // 5.12 s of presents: one window closes at t = 5.008 s
    }
    script.push_back(1'000'000 + 320 * 16'000 + 7'000); // End, 7 ms after the last present
    TestHub hub{ScriptClock(script)};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    hub.NoteWork(WorkKind::PipelineRefused, 5'000);
    std::optional<WorkPeriod> first;
    u32 window = 0;
    for (u64 i = 0; i <= 320; ++i) {
        PushResult r = hub.Push();
        if (r.work) {
            first = r.work;
            window = r.window->index;
        }
    }
    hub.NoteWork(WorkKind::ImageUpload, 2'000);
    EndResult end = hub.End();
    REQUIRE(first.has_value());
    REQUIRE(end.work.has_value());
    CHECK(first->timed);
    CHECK(first->start_t_us == 0);
    CHECK(first->end_t_us == 313 * 16'000);
    CHECK(first->totals == WorkTally{});
    REQUIRE(first->before_first_present.has_value());
    const std::string line = FormatWorkLine(*first, window);
    INFO(line);
    CHECK(line.find("periodo de t=0.000 ms a t=5008.000 ms, 5.008 s") != std::string::npos);
    CHECK(line.find("a base do t_ms do CSV") != std::string::npos);
    CHECK(line.find("antes do primeiro present (em nenhum intervalo e fora do periodo): pipelines construidos 0 (0.0 ms), "
                    "recusados 1 (5.0 ms)") != std::string::npos);
    CHECK(line.find("de um present a outro") != std::string::npos);
    CHECK(line.find("BuildNewGraphicsPipeline") != std::string::npos); // what the times cover (Walk-D8)
    // The final period: from the end of the last window to the end of the session, with its closed intervals; the tail
    // apart, from the last present (t = 5120 ms) to the end (Walk-B5, 26): the start of the period is not called the last
    // present.
    CHECK(end.work->partial);
    CHECK(end.work->start_t_us == 313 * 16'000);
    CHECK(end.work->end_t_us == 320 * 16'000 + 7'000);
    CHECK(end.work->last_present_t_us == 320 * 16'000);
    CHECK(end.work->intervals == 7);
    const std::string tail = FormatWorkLine(*end.work, 2);
    INFO(tail);
    CHECK(tail.find("janela #2 parcial: periodo final nao lido de t=5008.000 ms (o fim da ultima janela) ao fim da sessao em "
                    "t=5127.000 ms, 0.119 s") != std::string::npos);
    CHECK(tail.find("cauda sem present que a feche, de t=5120.000 ms (o ultimo present) a t=5127.000 ms (7.000 ms), nao e "
                    "quadro: pipelines construidos 0 (0.0 ms), recusados 0 (0.0 ms), enfileirados 0 (0.0 ms); envios de "
                    "imagem 1 (2.0 ms)") != std::string::npos);
    CHECK(tail.find("5008.000 ms (o ultimo present)") == std::string::npos);
    CHECK(tail.find("de um present a outro") == std::string::npos);
    CHECK(tail.find("antes do primeiro present") == std::string::npos);
}

TEST_CASE("W16 the final period with presents after the last window is not the tail", "[frame_stats][frame_stats_work]") {
    // Walk-B5 (24, 26), the reviewer's probe: presents at t = 0 and 1000 ms, the end at 1007 ms, no window closed. The
    // final period runs from 0 to 1007 ms with one closed interval; the tail is the 7 ms after the last present.
    TestHub hub{ScriptClock({0, 1'000'000, 1'007'000})};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    (void)hub.Push();
    hub.NoteWork(WorkKind::PipelineBuilt, 400);  // ends in the closed interval 0..1000 ms
    (void)hub.Push();
    hub.NoteWork(WorkKind::PipelineRefused, 300); // ends in the tail
    EndResult end = hub.End();
    REQUIRE(end.work.has_value());
    const WorkPeriod& p = *end.work;
    CHECK(p.start_t_us == 0);
    CHECK(p.end_t_us == 1'007'000);
    CHECK(p.last_present_t_us == 1'000'000);
    CHECK(p.intervals == 1);
    CHECK(p.totals == Tally({{WorkKind::PipelineBuilt, 400}, {WorkKind::PipelineRefused, 300}}));
    REQUIRE(p.open_partial.has_value());
    CHECK(*p.open_partial == Tally({{WorkKind::PipelineRefused, 300}}));
    const std::string line = FormatWorkLine(p, 0);
    INFO(line);
    CHECK(line.find("periodo final nao lido de t=0.000 ms (o fim da ultima janela) ao fim da sessao em t=1007.000 ms, "
                    "1.007 s") != std::string::npos);
    CHECK(line.find("1 intervalos fechados") != std::string::npos);
    CHECK(line.find("cauda sem present que a feche, de t=1000.000 ms (o ultimo present) a t=1007.000 ms (7.000 ms)") !=
          std::string::npos);
    CHECK(line.find("t=0.000 ms (o ultimo present)") == std::string::npos);
    CHECK(line.find("Cauda da sessao: do ultimo present ao fim") == std::string::npos);
}

TEST_CASE("W14 a session with no present has no period limits, and its work is all before the first present", "[frame_stats][frame_stats_work]") {
    // Walk-B5: the clock is far from zero (as steady_clock is); the duration is unavailable, never the time since its epoch.
    TestHub hub{ScriptClock({9'000'000'000'000ULL})};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    hub.NoteWork(WorkKind::PipelineBuilt, 300);
    hub.NoteRefusal("x", 1);
    EndResult end = hub.End();
    REQUIRE(end.work.has_value());
    CHECK_FALSE(end.work->timed);
    CHECK(end.work->start_t_us == 0);
    CHECK(end.work->end_t_us == 0);
    CHECK(end.work->totals == WorkTally{});
    REQUIRE(end.work->before_first_present.has_value());
    CHECK(*end.work->before_first_present == Tally({{WorkKind::PipelineBuilt, 300}}));
    const std::string line = FormatWorkLine(*end.work, 0);
    INFO(line);
    CHECK(line.find("nenhum present na sessao: inicio, fim e duracao do periodo indisponiveis") != std::string::npos);
    CHECK(line.find("9000000") == std::string::npos);
    CHECK(line.find(" s (t:") == std::string::npos);
}

TEST_CASE("W15 the warning of calls outside the session prints the D2 work with its values", "[frame_stats][frame_stats_work]") {
    // Walk-B4: only D2 work before Begin, with a refusal; then only D2 work after End, with a refusal.
    {
        TestHub hub{ScriptClock({0, 1'000})};
        hub.NoteWork(WorkKind::ImageUpload, 5);
        hub.NoteRefusal("x", 1);
        hub.NoteWork(WorkKind::PipelineBuilt, 5);
        const HubCounters c = hub.Counters();
        REQUIRE(c.Any());
        const std::string line = FormatOutsideSessionLine(3, c);
        INFO(line);
        CHECK(line.find("[FrameStats] sessao 3: fora da sessao:") != std::string::npos);
        CHECK(line.find("trabalho_d2_antes_do_inicio=3 trabalho_d2_tardio=0") != std::string::npos);
        CHECK(line.find("antes_do_inicio=0 chamadas_tardias=0") != std::string::npos);
    }
    {
        TestHub hub{ScriptClock({0, 1'000})};
        REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
        (void)hub.Push();
        (void)hub.End();
        hub.NoteRefusal("x", 1);
        hub.NoteWork(WorkKind::PipelineRefused, 9);
        const HubCounters c = hub.Counters();
        REQUIRE(c.Any());
        const std::string line = FormatOutsideSessionLine(4, c);
        INFO(line);
        CHECK(line.find("trabalho_d2_antes_do_inicio=0 trabalho_d2_tardio=2") != std::string::npos);
    }
}

TEST_CASE("W17 a new compute pipeline is its own kind of work, in the totals, the worst interval and the line",
          "[frame_stats][frame_stats_work]") {
    // docs/speed-round.md V4.3 item 5: CreateComputePipeline on the back thread, apart from the graphics builds.
    TestHub hub{ScriptClock({0, 16'000, 140'000})};
    REQUIRE(hub.Begin(FiveSecondWindows()) == BeginStatus::Ok);
    (void)hub.Push();
    hub.NoteWork(WorkKind::ComputeBuilt, 120'000);
    hub.NoteWork(WorkKind::PipelineBuilt, 3'000);
    (void)hub.Push();
    const auto p = hub.ReadWork();
    REQUIRE(p.has_value());
    CHECK(p->totals == Tally({{WorkKind::ComputeBuilt, 120'000}, {WorkKind::PipelineBuilt, 3'000}}));
    CHECK(p->totals.count[static_cast<int>(WorkKind::ImageUpload)] == 0);
    REQUIRE(p->worst.has_value());
    CHECK(p->worst->work.count[static_cast<int>(WorkKind::ComputeBuilt)] == 1);
    CHECK(p->worst->work.us[static_cast<int>(WorkKind::ComputeBuilt)] == 120'000);
    const std::string line = FormatWorkLine(*p, 1);
    INFO(line);
    CHECK(line.find("totais: pipelines construidos 1 (3.0 ms), recusados 0 (0.0 ms), enfileirados 0 (0.0 ms); envios de "
                    "imagem 0 (0.0 ms); computes novos 1 (120.0 ms)") != std::string::npos);
    CHECK(line.find("computes novos: CreateComputePipeline na thread de tras") != std::string::npos);
}

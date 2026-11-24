// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Experiment QR-1 (policy qmd_read): video_core/qmd_read.h. Run by tools/frame-stats-harness and its
// qmd-read-mutants.py.

#include <cstdint>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/qmd_read.h"

namespace {
namespace Q = VideoCommon::QmdRead;

Q::Descriptor Filled(std::uint32_t seed) {
    Q::Descriptor d{};
    for (std::size_t i = 0; i < d.size(); ++i) {
        d[i] = seed + static_cast<std::uint32_t>(i);
    }
    return d;
}

/// What a Fetch asked for: the reads it made, in order, and the differences it reported.
struct Probe {
    Q::Descriptor memory = Filled(100);  ///< what the direct read returns
    Q::Descriptor flushed = Filled(100); ///< what the flushing read returns
    bool modified = false;
    std::vector<std::string> calls;
    std::vector<std::uint64_t> reported;
    Q::Counters counters;
    Q::Descriptor out{};
    void Run(Q::Mode mode) {
        Q::Fetch(
            mode, out, counters,
            [&](Q::Descriptor& d) { calls.emplace_back("direct"); d = memory; },
            [&](Q::Descriptor& d) { calls.emplace_back("flush"); d = flushed; },
            [&] { calls.emplace_back("modified"); return modified; },
            [&](std::uint64_t mask) { reported.push_back(mask); });
    }
};
} // namespace

TEST_CASE("qmd read: each mode makes its own reads and nothing else", "[qmd-read]") {
    CHECK(Q::PlanFor(Q::Mode::Flush).read_flush);
    CHECK_FALSE(Q::PlanFor(Q::Mode::Flush).read_direct);
    CHECK_FALSE(Q::PlanFor(Q::Mode::Flush).compare);
    CHECK_FALSE(Q::PlanFor(Q::Mode::Flush).use_direct);
    CHECK(Q::PlanFor(Q::Mode::Direct).read_direct);
    CHECK_FALSE(Q::PlanFor(Q::Mode::Direct).read_flush);
    CHECK_FALSE(Q::PlanFor(Q::Mode::Direct).compare);
    CHECK(Q::PlanFor(Q::Mode::Direct).use_direct);
    CHECK(Q::PlanFor(Q::Mode::Verify).read_direct);
    CHECK(Q::PlanFor(Q::Mode::Verify).read_flush);
    CHECK(Q::PlanFor(Q::Mode::Verify).compare);
    CHECK_FALSE(Q::PlanFor(Q::Mode::Verify).use_direct);
}

TEST_CASE("qmd read: flush reads through the flushing path only and counts nothing", "[qmd-read]") {
    Probe p;
    p.memory = Filled(1);
    p.flushed = Filled(7);
    p.modified = true;
    p.Run(Q::Mode::Flush);
    CHECK(p.calls == std::vector<std::string>{"flush"});
    CHECK(p.out == Filled(7));
    const Q::Totals t = Q::Take(p.counters);
    CHECK(t.reads == 0);
    CHECK(t.region_modified == 0);
    CHECK(t.mismatched_reads == 0);
    CHECK(p.reported.empty());
}

TEST_CASE("qmd read: direct reads memory only, uses it, and counts the read", "[qmd-read]") {
    Probe p;
    p.memory = Filled(1);
    p.flushed = Filled(7);
    p.Run(Q::Mode::Direct);
    CHECK(p.calls == std::vector<std::string>{"direct"});
    CHECK(p.out == Filled(1));
    p.Run(Q::Mode::Direct);
    const Q::Totals t = Q::Take(p.counters);
    CHECK(t.reads == 2);
    CHECK(t.mismatched_reads == 0);
    CHECK(p.reported.empty());
}

TEST_CASE("qmd read: verify uses the flushing read, whatever memory says", "[qmd-read]") {
    Probe p;
    p.memory = Filled(1);
    p.flushed = Filled(7);
    p.Run(Q::Mode::Verify);
    CHECK(p.out == Filled(7));
    CHECK(p.calls == std::vector<std::string>{"modified", "direct", "flush"});
}

TEST_CASE("qmd read: verify with equal descriptors counts a read and no difference", "[qmd-read]") {
    Probe p;
    p.modified = true;
    p.Run(Q::Mode::Verify);
    p.modified = false;
    p.Run(Q::Mode::Verify);
    const Q::Totals t = Q::Take(p.counters);
    CHECK(t.reads == 2);
    CHECK(t.region_modified == 1);
    CHECK(t.mismatched_reads == 0);
    CHECK(t.differing_words == 0);
    CHECK(t.mismatched_total == 0);
    CHECK(p.reported.empty());
}

TEST_CASE("qmd read: verify names the words that differ and counts them", "[qmd-read]") {
    Probe p;
    p.flushed[3] ^= 1;
    p.flushed[40] ^= 0x80000000u;
    p.flushed[63] += 5;
    p.Run(Q::Mode::Verify);
    const std::uint64_t expected = (std::uint64_t{1} << 3) | (std::uint64_t{1} << 40) | (std::uint64_t{1} << 63);
    REQUIRE(p.reported.size() == 1);
    CHECK(p.reported[0] == expected);
    CHECK(Q::WordList(p.reported[0]) == "3 40 63");
    const Q::Totals t = Q::Take(p.counters);
    CHECK(t.mismatched_reads == 1);
    CHECK(t.differing_words == 3);
    CHECK(t.mismatched_total == 1);
    CHECK(p.out == p.flushed);
}

TEST_CASE("qmd read: differing words are compared one by one, first and last included", "[qmd-read]") {
    const Q::Descriptor a = Filled(5);
    Q::Descriptor b = a;
    CHECK(Q::DifferingWords(a, b) == 0);
    b[0] += 1;
    CHECK(Q::DifferingWords(a, b) == 1);
    b[63] += 1;
    CHECK(Q::DifferingWords(a, b) == (std::uint64_t{1} | (std::uint64_t{1} << 63)));
    CHECK(Q::WordList(0) == "");
}

TEST_CASE("qmd read: only the first sixteen differences are reported, all are counted; the total survives Take",
          "[qmd-read]") {
    Probe p;
    p.flushed[10] ^= 1;
    for (int i = 0; i < 20; ++i) {
        p.Run(Q::Mode::Verify);
    }
    CHECK(p.reported.size() == Q::kLoggedDifferences);
    Q::Totals t = Q::Take(p.counters);
    CHECK(t.reads == 20);
    CHECK(t.mismatched_reads == 20);
    CHECK(t.mismatched_total == 20);
    p.Run(Q::Mode::Verify);
    t = Q::Take(p.counters);
    CHECK(t.mismatched_reads == 1);
    CHECK(t.mismatched_total == 21); // the total is not reset by Take
    CHECK(p.reported.size() == Q::kLoggedDifferences);
}

TEST_CASE("qmd read: Take hands over the window and starts the next one empty", "[qmd-read]") {
    Probe p;
    p.Run(Q::Mode::Direct);
    CHECK(Q::Take(p.counters).reads == 1);
    CHECK(Q::Take(p.counters).reads == 0);
}

TEST_CASE("qmd read: the report line says the mode and the verify fields only for verify", "[qmd-read]") {
    Q::Totals t;
    t.reads = 200;
    t.region_modified = 100;
    t.mismatched_reads = 4;
    t.differing_words = 9;
    t.mismatched_total = 12;
    const std::string direct = Q::Format(t, 2.0, Q::Mode::Direct);
    CHECK(direct == "QMD reads (qmd_read, QR-1): qmd_read=direct; reads 100/s");
    const std::string verify = Q::Format(t, 2.0, Q::Mode::Verify);
    CHECK(verify == "QMD reads (qmd_read, QR-1): qmd_read=verify; reads 100/s; region marked GPU-modified 50/s; verify "
                    "mismatches (must be 0) 2/s, 4 in the window, 12 in total; words differing 9 in the window");
}

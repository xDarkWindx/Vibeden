// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Experiment QR-1 (policy qmd_read): video_core/qmd_read.h. Run by tools/frame-stats-harness and its
// qmd-read-mutants.py.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/qmd_read.h"

namespace {
namespace Q = VideoCommon::QmdRead;
using Mode = Q::Mode;
using Scope = Q::Scope;
using Source = Q::Source;

Q::Descriptor Filled(std::uint32_t seed) {
    Q::Descriptor d{};
    for (std::size_t i = 0; i < d.size(); ++i) {
        d[i] = seed + static_cast<std::uint32_t>(i);
    }
    return d;
}

/// What a Fetch asked for: the reads it made, in order, and the differences it reported. The three sources return
/// different words unless a case makes them equal.
struct Probe {
    Q::Descriptor registers = Filled(1000);
    Q::Descriptor memory = Filled(2000);
    Q::Descriptor flushed = Filled(3000);
    bool modified = false;
    std::vector<std::string> calls;
    std::vector<std::pair<Scope, std::uint64_t>> reported;
    Q::Counters counters;
    Q::Descriptor out{};
    void Equal() {
        memory = registers = flushed;
    }
    void Run(Mode mode, Scope scope) {
        Q::Fetch(
            mode, scope, out, counters,
            [&](Q::Descriptor& d) { calls.emplace_back("registers"); d = registers; },
            [&](Q::Descriptor& d) { calls.emplace_back("memory"); d = memory; },
            [&](Q::Descriptor& d) { calls.emplace_back("flush"); d = flushed; },
            [&] { calls.emplace_back("modified"); return modified; },
            [&](Scope s, std::uint64_t mask) { reported.emplace_back(s, mask); });
    }
};
using Calls = std::vector<std::string>;
} // namespace

TEST_CASE("qmd read: the source of each mode and scope", "[qmd-read]") {
    // flush: today's read in both scopes.
    CHECK(Q::PlanFor(Mode::Flush, Scope::Inline).fast == Source::Flush);
    CHECK(Q::PlanFor(Mode::Flush, Scope::Other).fast == Source::Flush);
    // inline: the registers for the inline launch's read, today's read for the others.
    CHECK(Q::PlanFor(Mode::Inline, Scope::Inline).fast == Source::Registers);
    CHECK(Q::PlanFor(Mode::Inline, Scope::Other).fast == Source::Flush);
    // direct: the registers, and memory as it is for the others.
    CHECK(Q::PlanFor(Mode::Direct, Scope::Inline).fast == Source::Registers);
    CHECK(Q::PlanFor(Mode::Direct, Scope::Other).fast == Source::Memory);
    // verify: the way of direct, compared with today's.
    CHECK(Q::PlanFor(Mode::Verify, Scope::Inline).fast == Source::Registers);
    CHECK(Q::PlanFor(Mode::Verify, Scope::Other).fast == Source::Memory);
    for (const Mode mode : {Mode::Flush, Mode::Inline, Mode::Direct}) {
        for (const Scope scope : {Scope::Inline, Scope::Other}) {
            CHECK_FALSE(Q::PlanFor(mode, scope).compare);
        }
    }
    CHECK(Q::PlanFor(Mode::Verify, Scope::Inline).compare);
    CHECK(Q::PlanFor(Mode::Verify, Scope::Other).compare);
}

TEST_CASE("qmd read: flush reads through the flushing path only and counts nothing", "[qmd-read]") {
    for (const Scope scope : {Scope::Inline, Scope::Other}) {
        Probe p;
        p.modified = true;
        p.Run(Mode::Flush, scope);
        CHECK(p.calls == Calls{"flush"});
        CHECK(p.out == Filled(3000));
        const Q::Totals t = Q::Take(p.counters);
        CHECK(t[Scope::Inline].reads == 0);
        CHECK(t[Scope::Other].reads == 0);
        CHECK_FALSE(t.Mismatched());
        CHECK(p.reported.empty());
    }
}

TEST_CASE("qmd read: inline serves the inline scope from the registers and flushes the other", "[qmd-read]") {
    Probe p;
    p.Run(Mode::Inline, Scope::Inline);
    CHECK(p.calls == Calls{"registers"});
    CHECK(p.out == Filled(1000));
    p.calls.clear();
    p.Run(Mode::Inline, Scope::Other);
    CHECK(p.calls == Calls{"flush"});
    CHECK(p.out == Filled(3000));
    const Q::Totals t = Q::Take(p.counters);
    CHECK(t[Scope::Inline].reads == 1);
    CHECK(t[Scope::Other].reads == 1);
}

TEST_CASE("qmd read: direct serves the inline scope from the registers and the other from memory", "[qmd-read]") {
    Probe p;
    p.Run(Mode::Direct, Scope::Inline);
    CHECK(p.calls == Calls{"registers"});
    CHECK(p.out == Filled(1000));
    p.calls.clear();
    p.Run(Mode::Direct, Scope::Other);
    p.Run(Mode::Direct, Scope::Other);
    CHECK(p.calls == Calls{"memory", "memory"});
    CHECK(p.out == Filled(2000));
    const Q::Totals t = Q::Take(p.counters);
    CHECK(t[Scope::Inline].reads == 1);
    CHECK(t[Scope::Other].reads == 2);
    CHECK_FALSE(t.Mismatched());
    CHECK(p.reported.empty());
}

TEST_CASE("qmd read: verify uses the flushing read in both scopes, whatever the others say", "[qmd-read]") {
    Probe p;
    p.Run(Mode::Verify, Scope::Inline);
    CHECK(p.out == Filled(3000));
    CHECK(p.calls == Calls{"modified", "registers", "flush"});
    p.calls.clear();
    p.Run(Mode::Verify, Scope::Other);
    CHECK(p.out == Filled(3000));
    CHECK(p.calls == Calls{"modified", "memory", "flush"});
}

TEST_CASE("qmd read: verify with equal descriptors counts reads and no difference", "[qmd-read]") {
    Probe p;
    p.Equal();
    p.modified = true;
    p.Run(Mode::Verify, Scope::Inline);
    p.modified = false;
    p.Run(Mode::Verify, Scope::Other);
    p.Run(Mode::Verify, Scope::Other);
    const Q::Totals t = Q::Take(p.counters);
    CHECK(t[Scope::Inline].reads == 1);
    CHECK(t[Scope::Other].reads == 2);
    CHECK(t[Scope::Inline].region_modified == 1);
    CHECK(t[Scope::Other].region_modified == 0);
    CHECK_FALSE(t.Mismatched());
    CHECK(t[Scope::Inline].differing_words == 0);
    CHECK(t[Scope::Other].mismatched_total == 0);
    CHECK(p.reported.empty());
}

TEST_CASE("qmd read: verify counts and names the differences apart by scope", "[qmd-read]") {
    Probe p;
    p.Equal();
    p.registers[3] ^= 1; // the inline scope differs in word 3 only
    p.memory[40] ^= 0x80000000u;
    p.memory[63] += 5; // the other scope differs in words 40 and 63
    p.Run(Mode::Verify, Scope::Inline);
    p.Run(Mode::Verify, Scope::Other);
    REQUIRE(p.reported.size() == 2);
    CHECK(p.reported[0].first == Scope::Inline);
    CHECK(p.reported[0].second == (std::uint64_t{1} << 3));
    CHECK(p.reported[1].first == Scope::Other);
    CHECK(p.reported[1].second == ((std::uint64_t{1} << 40) | (std::uint64_t{1} << 63)));
    CHECK(Q::WordList(p.reported[1].second) == "40 63");
    const Q::Totals t = Q::Take(p.counters);
    CHECK(t.Mismatched());
    CHECK(t[Scope::Inline].mismatched_reads == 1);
    CHECK(t[Scope::Inline].differing_words == 1);
    CHECK(t[Scope::Other].mismatched_reads == 1);
    CHECK(t[Scope::Other].differing_words == 2);
    CHECK(p.out == p.flushed);
}

TEST_CASE("qmd read: a difference in one scope alone raises the alarm", "[qmd-read]") {
    Probe p;
    p.Equal();
    p.memory[1] ^= 1;
    p.Run(Mode::Verify, Scope::Inline);
    CHECK_FALSE(Q::Take(p.counters).Mismatched());
    p.Run(Mode::Verify, Scope::Other);
    const Q::Totals t = Q::Take(p.counters);
    CHECK(t.Mismatched());
    CHECK(t[Scope::Inline].mismatched_reads == 0);
    p.Equal();
    p.registers[2] ^= 1;
    p.Run(Mode::Verify, Scope::Other);
    CHECK_FALSE(Q::Take(p.counters).Mismatched());
    p.Run(Mode::Verify, Scope::Inline);
    CHECK(Q::Take(p.counters).Mismatched()); // an inline difference alone breaks the "exact"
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

TEST_CASE("qmd read: the first sixteen differences of each scope are reported, all are counted; the total survives Take",
          "[qmd-read]") {
    Probe p;
    p.Equal();
    p.registers[10] ^= 1;
    p.memory[11] ^= 1;
    for (int i = 0; i < 20; ++i) {
        p.Run(Mode::Verify, Scope::Inline);
    }
    CHECK(p.reported.size() == Q::kLoggedDifferences);
    for (int i = 0; i < 3; ++i) {
        p.Run(Mode::Verify, Scope::Other); // the other scope has its own sixteen
    }
    CHECK(p.reported.size() == Q::kLoggedDifferences + 3);
    Q::Totals t = Q::Take(p.counters);
    CHECK(t[Scope::Inline].reads == 20);
    CHECK(t[Scope::Inline].mismatched_reads == 20);
    CHECK(t[Scope::Inline].mismatched_total == 20);
    CHECK(t[Scope::Other].mismatched_total == 3);
    p.Run(Mode::Verify, Scope::Inline);
    t = Q::Take(p.counters);
    CHECK(t[Scope::Inline].mismatched_reads == 1);
    CHECK(t[Scope::Inline].mismatched_total == 21); // the total is not reset by Take
    CHECK(p.reported.size() == Q::kLoggedDifferences + 3);
}

TEST_CASE("qmd read: Take hands over the window and starts the next one empty", "[qmd-read]") {
    Probe p;
    p.Run(Mode::Direct, Scope::Other);
    CHECK(Q::Take(p.counters)[Scope::Other].reads == 1);
    CHECK(Q::Take(p.counters)[Scope::Other].reads == 0);
}

TEST_CASE("qmd read: the report line says the mode, both read counts, and the verify fields only for verify",
          "[qmd-read]") {
    Q::Totals t;
    t[Scope::Inline] = {200, 100, 4, 9, 12};
    t[Scope::Other] = {40, 20, 2, 3, 5};
    CHECK(Q::Format(t, 2.0, Mode::Direct) == "QMD reads (qmd_read, QR-1): qmd_read=direct; reads inline 100/s, other 20/s");
    CHECK(Q::Format(t, 2.0, Mode::Inline) == "QMD reads (qmd_read, QR-1): qmd_read=inline; reads inline 100/s, other 20/s");
    CHECK(Q::Format(t, 2.0, Mode::Verify) ==
          "QMD reads (qmd_read, QR-1): qmd_read=verify; reads inline 100/s, other 20/s; inline: region marked "
          "GPU-modified 50/s, verify mismatches (must be 0) 2/s, 4 in the window, 12 in total, words differing 9; other: "
          "region marked GPU-modified 10/s, verify mismatches (must be 0) 1/s, 2 in the window, 5 in total, words "
          "differing 3");
}

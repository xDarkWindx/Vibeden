// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Experiment QR-1 (qmd_read=inline, always since E1-B): video_core/qmd_read.h. Run by tools/frame-stats-harness and its
// qmd-read-mutants.py.

#include <cstdint>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/qmd_read.h"

namespace {
namespace Q = VideoCommon::QmdRead;
using Scope = Q::Scope;

Q::Descriptor Filled(std::uint32_t seed) {
    Q::Descriptor d{};
    for (std::size_t i = 0; i < d.size(); ++i) {
        d[i] = seed + static_cast<std::uint32_t>(i);
    }
    return d;
}

/// What a Fetch asked for: the reads it made, in order. The two sources return different words.
struct Probe {
    Q::Descriptor registers = Filled(1000);
    Q::Descriptor flushed = Filled(3000);
    std::vector<std::string> calls;
    Q::Counters counters;
    Q::Descriptor out{};
    void Run(Scope scope) {
        Q::Fetch(
            scope, out, counters,
            [&](Q::Descriptor& d) { calls.emplace_back("registers"); d = registers; },
            [&](Q::Descriptor& d) { calls.emplace_back("flush"); d = flushed; });
    }
};
using Calls = std::vector<std::string>;
} // namespace

TEST_CASE("qmd read: the inline scope is served from the registers and the other flushes", "[qmd-read]") {
    Probe p;
    p.Run(Scope::Inline);
    CHECK(p.calls == Calls{"registers"});
    CHECK(p.out == Filled(1000));
    p.calls.clear();
    p.Run(Scope::Other);
    CHECK(p.calls == Calls{"flush"});
    CHECK(p.out == Filled(3000));
    const Q::Totals t = Q::Take(p.counters);
    CHECK(t[Scope::Inline] == 1);
    CHECK(t[Scope::Other] == 1);
}

TEST_CASE("qmd read: each scope counts its own reads", "[qmd-read]") {
    Probe p;
    for (int i = 0; i < 3; ++i) {
        p.Run(Scope::Inline);
    }
    p.Run(Scope::Other);
    const Q::Totals t = Q::Take(p.counters);
    CHECK(t[Scope::Inline] == 3);
    CHECK(t[Scope::Other] == 1);
}

TEST_CASE("qmd read: Take hands over the window and starts the next one empty", "[qmd-read]") {
    Probe p;
    p.Run(Scope::Other);
    CHECK(Q::Take(p.counters)[Scope::Other] == 1);
    CHECK(Q::Take(p.counters)[Scope::Other] == 0);
}

TEST_CASE("qmd read: the report line says both read counts", "[qmd-read]") {
    Q::Totals t;
    t.reads = {200, 40};
    CHECK(Q::Format(t, 2.0) == "QMD reads (qmd_read, QR-1): qmd_read=inline; reads inline 100/s, other 20/s");
    CHECK(std::string{Q::ScopeName(Scope::Inline)} == "inline");
    CHECK(std::string{Q::ScopeName(Scope::Other)} == "other");
}

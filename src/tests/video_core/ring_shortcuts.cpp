// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 23 (RR1): the pure decisions and the statistics line of video_core/ring_shortcuts.h. Run by
// tools/frame-stats-harness (the [ring-shortcuts] cases) and by the emulator's test target.

#include <cstdint>

#include <catch2/catch_test_macros.hpp>
#include "video_core/ring_shortcuts.h"

namespace RS = VideoCommon::RingShortcuts;
namespace DS = VideoCommon::DrawShortcuts;

TEST_CASE("ring shortcuts: a macro write is marked quiet only with the policy on and a method that executes nothing",
          "[ring-shortcuts]") {
    CHECK(RS::MarkQuietMacroWrite(true, false));
    CHECK_FALSE(RS::MarkQuietMacroWrite(false, false));
    CHECK_FALSE(RS::MarkQuietMacroWrite(true, true));
    CHECK_FALSE(RS::MarkQuietMacroWrite(false, true));
}

TEST_CASE("ring shortcuts: the back takes the short path only for a marked, still non-executable method inside the registers",
          "[ring-shortcuts]") {
    constexpr std::uint32_t registers = 0xe00;
    CHECK(RS::RouteQuietMacroWrite(true, false, 0x10, registers));
    CHECK(RS::RouteQuietMacroWrite(true, false, registers - 1, registers));
    CHECK_FALSE(RS::RouteQuietMacroWrite(false, false, 0x10, registers)); // not marked
    CHECK_FALSE(RS::RouteQuietMacroWrite(true, true, 0x10, registers));   // executes something now
    CHECK_FALSE(RS::RouteQuietMacroWrite(true, false, registers, registers));
    CHECK_FALSE(RS::RouteQuietMacroWrite(true, false, registers + 5, registers));
}

TEST_CASE("ring shortcuts: the translation memo answers inside its page, with its generation, and nothing else",
          "[ring-shortcuts]") {
    RS::TranslationMemo memo;
    CHECK_FALSE(memo.Valid());
    CHECK_FALSE(memo.Lookup(0x1000, 4, 7).has_value());
    // GPU 0x1234 maps to device 0x9234: the page 0x1000 maps to 0x9000.
    memo.Fill(0x1234, 0x9234, 7);
    CHECK(memo.Valid());
    CHECK(memo.Lookup(0x1234, 4, 7) == 0x9234);
    CHECK(memo.Lookup(0x1000, 4, 7) == 0x9000);
    CHECK(memo.Lookup(0x1ffc, 4, 7) == 0x9ffc);
    // The last byte of the page is still inside; one more crosses.
    CHECK(memo.Lookup(0x1ffc, 4, 7).has_value());
    CHECK_FALSE(memo.Lookup(0x1ffd, 4, 7).has_value());
    CHECK_FALSE(memo.Lookup(0x1ff0, 0x20, 7).has_value());
    // Another page.
    CHECK_FALSE(memo.Lookup(0x2000, 4, 7).has_value());
    CHECK_FALSE(memo.Lookup(0x0ffc, 4, 7).has_value());
    // The generation moved (either way).
    CHECK_FALSE(memo.Lookup(0x1234, 4, 8).has_value());
    CHECK_FALSE(memo.Lookup(0x1234, 4, 6).has_value());
    // Empty and wrapping ranges.
    CHECK_FALSE(memo.Lookup(0x1234, 0, 7).has_value());
    CHECK_FALSE(memo.Lookup(~std::uint64_t{0} - 1, 8, 7).has_value());
    // An empty range at address 0 would wrap to the top of the address space: still no answer.
    memo.Fill(0x0, 0x4000, 7);
    CHECK(memo.Lookup(0x8, 4, 7) == 0x4008);
    CHECK_FALSE(memo.Lookup(0x0, 0, 7).has_value());
    memo.Fill(0x1234, 0x9234, 7);
    // Refilled for another page: the first is gone.
    memo.Fill(0x5000, 0x20000, 9);
    CHECK_FALSE(memo.Lookup(0x1234, 4, 7).has_value());
    CHECK(memo.Lookup(0x5008, 8, 9) == 0x20008);
    memo.Drop();
    CHECK_FALSE(memo.Valid());
    CHECK_FALSE(memo.Lookup(0x5008, 8, 9).has_value());
}

TEST_CASE("ring shortcuts: the accumulator is skipped only with the policy, the bits and no pending removal, bits asked first",
          "[ring-shortcuts]") {
    for (const bool policy : {false, true}) {
        for (const bool bits : {false, true}) {
            for (const bool removals : {false, true}) {
                int bits_asked = 0;
                int removals_asked = 0;
                const bool skip = RS::MaySkipAccumulator(
                    policy, [&] { ++bits_asked; return bits; }, [&] { ++removals_asked; return removals; });
                INFO(policy << bits << removals);
                CHECK(skip == (policy && bits && !removals));
                // Nothing is asked with the policy off; the removals are asked only after the bits said yes.
                CHECK(bits_asked == (policy ? 1 : 0));
                CHECK(removals_asked == (policy && bits ? 1 : 0));
            }
        }
    }
}

TEST_CASE("ring shortcuts: the Ring shortcuts line and its counters", "[ring-shortcuts]") {
    RS::Counters counters;
    for (int i = 0; i < 6; ++i) RS::NoteMacroWrite(counters, true);
    for (int i = 0; i < 2; ++i) RS::NoteMacroWrite(counters, false);
    // 10 short constant buffer writes: 8 memo hits, 5 left out; 2 took the path of before.
    for (int i = 0; i < 10; ++i) RS::NoteConstBufferWrite(counters, i < 8, i < 5);
    for (int i = 0; i < 2; ++i) RS::NoteConstBufferFallback(counters);
    RS::NoteConstBufferVerdict(counters, DS::BitsVerdict::NotAsked);
    RS::NoteConstBufferVerdict(counters, DS::BitsVerdict::Agree);
    RS::NoteConstBufferVerdict(counters, DS::BitsVerdict::Agree);
    RS::NoteConstBufferVerdict(counters, DS::BitsVerdict::Disagree);
    RS::NoteConstBufferVerdict(counters, DS::BitsVerdict::Raced);
    RS::NoteConstBufferVerdict(counters, DS::BitsVerdict::Raced);
    for (int i = 0; i < 4; ++i) RS::NoteCompactReport(counters);
    const auto totals = RS::Take(counters, true);
    CHECK(totals.macro_short == 6);
    CHECK(totals.macro_full == 2);
    CHECK(totals.cb_short == 10);
    CHECK(totals.cb_memo_hits == 8);
    CHECK(totals.cb_left_out == 5);
    CHECK(totals.cb_fallback == 2);
    CHECK(totals.cb_checked == 5);
    CHECK(totals.cb_disagreed == 1);
    CHECK(totals.cb_raced == 2);
    CHECK(totals.reports_compact == 4);
    CHECK(RS::Format(totals, 2.0) ==
          "Ring shortcuts (draw-path-plan 23): macro writes to methods that execute nothing, short path 3/s, full path 1/s; "
          "constant buffer words, short write 5/s (translation memo hit 80.0%, left out of the accumulator 50.0%), path of "
          "before 1/s; self-check of the left out: 5 classified, disagreements 1 (must be 0), raced with an arming 2; "
          "reports with the compact capture 2/s");
    // Take empties the counters; the policy off says only that.
    const auto again = RS::Take(counters, false);
    CHECK(again.macro_short == 0);
    CHECK(again.cb_disagreed == 0);
    CHECK(again.reports_compact == 0);
    CHECK(RS::Format(again, 1.0) == "Ring shortcuts (draw-path-plan 23): off");
}

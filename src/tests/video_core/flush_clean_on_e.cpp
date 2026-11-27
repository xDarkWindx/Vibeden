// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.60: the pure decision, the counters and the line of video_core/flush_clean_on_e.h. Run
// by tools/policy-harness (the [policy-pure] cases) and by the emulator's test target. The filters are lambdas here; the
// rasterizer passes the real ones (SessionGpuWrittenPages, the render pages' marks, the query cache's report pages).

#include <cstdint>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "core/policy_registry.h"
#include "video_core/flush_clean_on_e.h"

namespace FC = VideoCommon::FlushCleanOnE;

namespace {

struct Filters {
    bool written{};
    bool report{};
    bool behind{};
    bool image{};
    // Calls, to prove the laziness: a filter is asked only when its half is asked and the halves before it were clean.
    int written_calls{};
    int report_calls{};
    int behind_calls{};
    int image_calls{};
};

FC::Verdict Run(FC::Mode mode, bool on_engine, std::uint64_t addr, std::uint64_t size, FC::Halves halves, Filters& f) {
    return FC::Decide(
        mode, on_engine, addr, size, halves,
        [&](std::uint64_t, std::uint64_t) {
            ++f.written_calls;
            return f.written;
        },
        [&](std::uint64_t, std::uint64_t) {
            ++f.report_calls;
            return f.report;
        },
        [&] {
            ++f.behind_calls;
            return f.behind;
        },
        [&](std::uint64_t, std::uint64_t) {
            ++f.image_calls;
            return f.image;
        });
}

constexpr FC::Halves kAll{true, true, true};

} // namespace

TEST_CASE("policy flush_clean_on_e: the mode order and the names follow the registry", "[policy-pure]") {
    namespace P = Core::Policy;
    CHECK(static_cast<unsigned>(P::FlushCleanOnE::Off) == static_cast<unsigned>(FC::Mode::Off));
    CHECK(static_cast<unsigned>(P::FlushCleanOnE::On) == static_cast<unsigned>(FC::Mode::On));
    const auto& entry = P::kEntries[P::IndexOf("flush_clean_on_e")];
    REQUIRE(entry.modes.size() == 2);
    for (unsigned mode = 0; mode < 2; ++mode) {
        INFO(mode);
        CHECK(entry.modes[mode].name == FC::Name(static_cast<FC::Mode>(mode)));
    }
}

TEST_CASE("policy flush_clean_on_e: off, off E, address or size 0 and no half asked take the path of before",
          "[policy-pure]") {
    // Every filter says "nothing here": whatever is asked, the test must still not answer for the flush.
    Filters clean;
    CHECK(Run(FC::Mode::Off, true, 0x1000, 0x100, kAll, clean) == FC::Verdict::NotTested);
    CHECK(Run(FC::Mode::On, false, 0x1000, 0x100, kAll, clean) == FC::Verdict::NotTested);
    CHECK(Run(FC::Mode::On, true, 0, 0x100, kAll, clean) == FC::Verdict::NotTested);
    CHECK(Run(FC::Mode::On, true, 0x1000, 0, kAll, clean) == FC::Verdict::NotTested);
    CHECK(Run(FC::Mode::On, true, 0x1000, 0x100, FC::Halves{}, clean) == FC::Verdict::NotTested);
    // None of those asked a filter.
    CHECK(clean.written_calls + clean.report_calls + clean.behind_calls + clean.image_calls == 0);
    // The same flush with the policy on, on E, with a half asked, is answered.
    CHECK(Run(FC::Mode::On, true, 0x1000, 0x100, kAll, clean) == FC::Verdict::Skip);
}

TEST_CASE("policy flush_clean_on_e: each half holds a flush by itself and is clean without its page", "[policy-pure]") {
    {
        Filters f;
        f.written = true;
        CHECK(Run(FC::Mode::On, true, 0x1000, 0x10, {true, false, false}, f) == FC::Verdict::HeldBuffer);
        f.written = false;
        CHECK(Run(FC::Mode::On, true, 0x1000, 0x10, {true, false, false}, f) == FC::Verdict::Skip);
    }
    {
        Filters f;
        f.report = true;
        CHECK(Run(FC::Mode::On, true, 0x1000, 0x10, {false, true, false}, f) == FC::Verdict::HeldQuery);
        f.report = false;
        CHECK(Run(FC::Mode::On, true, 0x1000, 0x10, {false, true, false}, f) == FC::Verdict::Skip);
    }
    {
        // The texture half: R behind holds it whatever the image page says; R caught up holds it only with an image page.
        Filters f;
        f.behind = true;
        CHECK(Run(FC::Mode::On, true, 0x1000, 0x10, {false, false, true}, f) == FC::Verdict::HeldTextureBehind);
        f.image = true;
        CHECK(Run(FC::Mode::On, true, 0x1000, 0x10, {false, false, true}, f) == FC::Verdict::HeldTextureBehind);
        f.behind = false;
        CHECK(Run(FC::Mode::On, true, 0x1000, 0x10, {false, false, true}, f) == FC::Verdict::HeldTextureImage);
        f.image = false;
        CHECK(Run(FC::Mode::On, true, 0x1000, 0x10, {false, false, true}, f) == FC::Verdict::Skip);
    }
}

TEST_CASE("policy flush_clean_on_e: every combination of halves and filters against a direct oracle", "[policy-pure]") {
    for (unsigned halves_bits = 0; halves_bits < 8; ++halves_bits) {
        for (unsigned state = 0; state < 16; ++state) {
            const FC::Halves halves{(halves_bits & 1) != 0, (halves_bits & 2) != 0, (halves_bits & 4) != 0};
            Filters f;
            f.written = (state & 1) != 0;
            f.report = (state & 2) != 0;
            f.behind = (state & 4) != 0;
            f.image = (state & 8) != 0;
            INFO("halves " << halves_bits << " state " << state);
            // The oracle: the first half asked that holds the flush names it, in the order buffer, query, texture.
            FC::Verdict expected = FC::Verdict::Skip;
            if (halves_bits == 0) {
                expected = FC::Verdict::NotTested;
            } else if (halves.buffer && f.written) {
                expected = FC::Verdict::HeldBuffer;
            } else if (halves.query && f.report) {
                expected = FC::Verdict::HeldQuery;
            } else if (halves.texture && f.behind) {
                expected = FC::Verdict::HeldTextureBehind;
            } else if (halves.texture && f.image) {
                expected = FC::Verdict::HeldTextureImage;
            }
            CHECK(Run(FC::Mode::On, true, 0x2000, 0x2000, halves, f) == expected);
            // A filter of a half not asked is never called; a filter after a hold neither.
            CHECK((f.written_calls != 0) == halves.buffer);
            CHECK((f.report_calls != 0) == (halves.query && !(halves.buffer && f.written)));
            CHECK((f.behind_calls != 0) ==
                  (halves.texture && !(halves.buffer && f.written) && !(halves.query && f.report)));
            CHECK((f.image_calls != 0) == (f.behind_calls != 0 && !f.behind));
            // Off never answers, whatever the filters say.
            Filters g = f;
            g.written_calls = g.report_calls = g.behind_calls = g.image_calls = 0;
            CHECK(Run(FC::Mode::Off, true, 0x2000, 0x2000, halves, g) == FC::Verdict::NotTested);
            CHECK(g.written_calls + g.report_calls + g.behind_calls + g.image_calls == 0);
        }
    }
}

TEST_CASE("policy flush_clean_on_e: the counters count each verdict once and the window starts at zero", "[policy-pure]") {
    FC::Counters counters;
    counters.Note(FC::Verdict::NotTested); // counts nothing
    counters.Note(FC::Verdict::Skip);
    counters.Note(FC::Verdict::Skip);
    counters.Note(FC::Verdict::Skip);
    counters.Note(FC::Verdict::HeldBuffer);
    counters.Note(FC::Verdict::HeldQuery);
    counters.Note(FC::Verdict::HeldQuery);
    counters.Note(FC::Verdict::HeldTextureBehind);
    counters.Note(FC::Verdict::HeldTextureImage);
    FC::Counters::Add(counters.other_thread, 5);
    const FC::Snapshot window = counters.Take();
    CHECK(window.tested == 8);
    CHECK(window.skipped == 3);
    CHECK(window.held_buffer == 1);
    CHECK(window.held_query == 2);
    CHECK(window.held_texture_behind == 1);
    CHECK(window.held_texture_image == 1);
    CHECK(window.other_thread == 5);
    // Every tested flush is exactly one of the five outcomes.
    CHECK(window.tested == window.skipped + window.held_buffer + window.held_query + window.held_texture_behind +
                               window.held_texture_image);
    CHECK(FC::FormatLine(window, 2.0, FC::Mode::On) ==
          "Flush clean on E (flush_clean_on_e=on; 10.60): tested 4/s, skipped 2/s; held by buffer 0/s, query 1/s, texture "
          "with R behind 0/s, texture with an image page 0/s; not tested off E 2/s");
    const FC::Snapshot next = counters.Take();
    CHECK(next.tested == 0);
    CHECK(next.skipped == 0);
    CHECK(next.other_thread == 0);
    CHECK(FC::FormatLine(next, 1.0, FC::Mode::On).find("tested 0/s, skipped 0/s") != std::string::npos);
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Experiment (policy inline_upload_runs, docs/draw-path-plan.md 32.199): video_core/inline_upload_runs.h. Run by
// tools/frame-stats-harness and its inline-upload-runs-mutants.py.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/inline_upload_runs.h"

namespace {
namespace R = VideoCommon::InlineUploadRuns;

constexpr R::NextEntry Next(std::uint32_t index) {
    return R::NextEntry{.published = true, .method = true, .direct = true, .quiet = false, .index = index};
}

/// One flush of the model: the range it writes, relative to the upload's destination, and the held words it carried.
struct Flush {
    std::uint32_t begin;
    std::uint32_t end;
    std::uint32_t held;
    bool operator==(const Flush&) const = default;
};

/// The back's side of a run of `words` macro writes of the port, every one but the last continued by the next entry, as
/// Upload::State takes them: each word is held when MayHold says so (with `runs`), else it is a last call that flushes
/// what the upload holds. Upload::State::ProcessData's arithmetic: a word writes min(4, room) bytes.
std::vector<Flush> Model(bool runs, std::uint64_t dest, std::uint32_t copy_size, std::uint32_t words,
                         std::uint32_t start_offset = 0) {
    std::vector<Flush> flushes;
    std::uint32_t write_offset = start_offset;
    std::uint32_t flushed_offset = start_offset;
    std::uint32_t held = 0;
    for (std::uint32_t i = 0; i < words; ++i) {
        const bool continued = i + 1 < words;
        const bool hold = runs && continued && R::MayHold(true, dest, flushed_offset, write_offset, copy_size);
        write_offset += write_offset < copy_size ? (std::min)(4U, copy_size - write_offset) : 0U;
        if (hold) {
            ++held;
            continue;
        }
        if (write_offset != flushed_offset) {
            flushes.push_back({flushed_offset, write_offset, held});
        }
        flushed_offset = write_offset;
        held = 0;
    }
    return flushes;
}

/// The bytes the flushes cover, in order of the writes.
std::vector<std::uint32_t> Covered(const std::vector<Flush>& flushes) {
    std::vector<std::uint32_t> bytes;
    for (const Flush& f : flushes) {
        for (std::uint32_t b = f.begin; b < f.end; ++b) {
            bytes.push_back(b);
        }
    }
    return bytes;
}

} // namespace

TEST_CASE("inline_upload_runs: the next entry continues only as the same port's macro write", "[inline-upload-runs]") {
    CHECK(R::NextContinues(0x6d, Next(0x6d)));
    CHECK_FALSE(R::NextContinues(0x6d, Next(0x6c)));
    CHECK_FALSE(R::NextContinues(0x6c, Next(0x6d)));
    R::NextEntry next = Next(0x6d);
    next.published = false;
    CHECK_FALSE(R::NextContinues(0x6d, next));
    next = Next(0x6d);
    next.method = false;
    CHECK_FALSE(R::NextContinues(0x6d, next));
    next = Next(0x6d);
    next.direct = false;
    CHECK_FALSE(R::NextContinues(0x6d, next));
    next = Next(0x6d);
    next.quiet = true;
    CHECK_FALSE(R::NextContinues(0x6d, next));
}

TEST_CASE("inline_upload_runs: a word is held only inside the upload and the run's page", "[inline-upload-runs]") {
    // An upload that does not flush as it goes never holds.
    CHECK_FALSE(R::MayHold(false, 0x10000, 0, 0, 64));
    // Inside the page and the upload.
    CHECK(R::MayHold(true, 0x10000, 0, 0, 64));
    CHECK(R::MayHold(true, 0x10000, 0, 56, 64));
    // The next word is the last one of the upload: this one may still be held (the next flushes both).
    CHECK(R::MayHold(true, 0x10000, 0, 56, 64));
    // This word is the upload's last: the next writes nothing.
    CHECK_FALSE(R::MayHold(true, 0x10000, 0, 60, 64));
    // The upload is full.
    CHECK_FALSE(R::MayHold(true, 0x10000, 0, 64, 64));
    CHECK_FALSE(R::MayHold(true, 0x10000, 0, 68, 64));
    // A short last word: 62 bytes, the word at 56 is followed by two bytes (58 + 4 > 62 is cut, 60 to 62).
    CHECK(R::MayHold(true, 0x10000, 0, 56, 62));
    CHECK_FALSE(R::MayHold(true, 0x10000, 0, 58, 62));
    // The next word ends exactly at the page's end: held.
    CHECK(R::MayHold(true, 0x10ff8, 0, 0, 64));
    // The next word would start the next page: not held (the run would cross).
    CHECK_FALSE(R::MayHold(true, 0x10ff8, 0, 4, 64));
    // A long run: its next word ends the page (held), or starts the next one (not held: the run ends here).
    CHECK(R::MayHold(true, 0x10000, 0, 4088, 8192));
    CHECK_FALSE(R::MayHold(true, 0x10000, 0, 4092, 8192));
    // A run that starts in the next page, measured from its first byte.
    CHECK(R::MayHold(true, 0x10000, 4096, 4096, 8192));
    CHECK(R::MayHold(true, 0x10000, 4096, 8184, 8192));
    CHECK_FALSE(R::MayHold(true, 0x0f000, 0, 4096, 8192));
    // An unaligned destination: the word at 0x10ffa is in the page, the next one (0x10ffe to 0x11002) is not.
    CHECK_FALSE(R::MayHold(true, 0x10ffa, 0, 0, 64));
    // ... unless the next word is the upload's short last one, 0x10ffe and 0x10fff: then it stays in the page.
    CHECK(R::MayHold(true, 0x10ffa, 0, 0, 6));
    // A flushed offset past the write offset is not a state the upload can be in: never held.
    CHECK_FALSE(R::MayHold(true, 0x10000, 8, 4, 64));
}

TEST_CASE("inline_upload_runs: crossing a page", "[inline-upload-runs]") {
    CHECK_FALSE(R::CrossesPage(0x1000, 0));
    CHECK_FALSE(R::CrossesPage(0x1000, 4));
    CHECK_FALSE(R::CrossesPage(0x1000, 0x1000));
    CHECK(R::CrossesPage(0x1000, 0x1001));
    CHECK(R::CrossesPage(0x1ffc, 8));
    CHECK_FALSE(R::CrossesPage(0x1ffc, 4));
    CHECK(R::CrossesPage(0x1fff, 2));
}

TEST_CASE("inline_upload_runs: runs write the same bytes as words, in the same order, each inside one page",
          "[inline-upload-runs]") {
    struct Shape {
        std::uint64_t dest;
        std::uint32_t copy_size;
        std::uint32_t words;
    };
    for (const Shape s : {Shape{0x10000, 64, 16}, Shape{0x10ff0, 64, 16}, Shape{0x10ff2, 62, 16},
                          Shape{0x10000, 8192, 2048}, Shape{0x10800, 6000, 1500}, Shape{0x10000, 10, 3},
                          Shape{0x10000, 16, 6}, Shape{0x10ffc, 4, 1}, Shape{0x10000, 4, 2}}) {
        INFO(s.dest << " " << s.copy_size << " " << s.words);
        const auto words = Model(false, s.dest, s.copy_size, s.words);
        const auto runs = Model(true, s.dest, s.copy_size, s.words);
        CHECK(Covered(runs) == Covered(words));
        for (const Flush& f : runs) {
            // A run stays in its page (a lone word may straddle two, as it did on its own).
            if (f.held != 0) {
                CHECK_FALSE(R::CrossesPage(s.dest + f.begin, f.end - f.begin));
            } else {
                CHECK(f.end - f.begin <= 4);
            }
        }
        // Words: one flush per word that writes something, none held.
        for (const Flush& f : words) {
            CHECK(f.held == 0);
            CHECK(f.end - f.begin <= 4);
        }
    }
    // 64 bytes in one page: one upload instead of 16.
    CHECK(Model(true, 0x10000, 64, 16) == std::vector<Flush>{{0, 64, 15}});
    CHECK(Model(false, 0x10000, 64, 16).size() == 16);
    // 64 bytes over a page boundary at 16: two runs, split at the page.
    CHECK(Model(true, 0x10ff0, 64, 16) == std::vector<Flush>{{0, 16, 3}, {16, 64, 11}});
    // A whole page and more: one run per page.
    const auto big = Model(true, 0x10000, 8192, 2048);
    REQUIRE(big.size() == 2);
    CHECK(big[0] == Flush{0, 4096, 1023});
    CHECK(big[1] == Flush{4096, 8192, 1023});
    // Words past the upload's end write nothing and hold nothing.
    CHECK(Model(true, 0x10000, 4, 2) == std::vector<Flush>{{0, 4, 0}});
    // An unaligned destination: the word over the page boundary goes alone.
    CHECK(Model(true, 0x10ff2, 62, 16) == std::vector<Flush>{{0, 12, 2}, {12, 16, 0}, {16, 62, 11}});
    // A run that starts where an earlier one stopped.
    CHECK(Model(true, 0x10000, 64, 4, 32) == std::vector<Flush>{{32, 48, 3}});
}

TEST_CASE("inline_upload_runs: counters, alarms and their log limit", "[inline-upload-runs]") {
    R::Counters c;
    // A flush without held words is no run.
    CHECK_FALSE(R::NoteFlush(c, 0, 0x1ffc, 8, true));
    CHECK(c.runs.load() == 0);
    CHECK(c.crossed.load() == 0);
    // A run inside a page: counted with rates, not without.
    CHECK_FALSE(R::NoteFlush(c, 3, 0x1000, 16, true));
    CHECK_FALSE(R::NoteFlush(c, 3, 0x1000, 16, false));
    CHECK(c.runs.load() == 1);
    CHECK(c.crossed.load() == 0);
    // A run over two pages: counted whatever the rates, logged for the first kLoggedAlarms.
    for (std::uint64_t i = 0; i < R::kLoggedAlarms; ++i) {
        CHECK(R::NoteFlush(c, 1, 0x1ffc, 8, false));
    }
    CHECK_FALSE(R::NoteFlush(c, 1, 0x1ffc, 8, false));
    CHECK(c.crossed.load() == R::kLoggedAlarms + 1);
    CHECK(c.runs.load() == 1);
    // Dropped holds: counted in words, never logged past the limit (shared with the crossings).
    CHECK_FALSE(R::NoteDropped(c, 0));
    CHECK(c.dropped.load() == 0);
    CHECK_FALSE(R::NoteDropped(c, 5));
    CHECK(c.dropped.load() == 5);
    R::Counters fresh;
    CHECK(R::NoteDropped(fresh, 2));
    CHECK(fresh.dropped.load() == 2);
    CHECK(fresh.alarms_total.load() == 1);

    c.uploads = 300;
    c.bytes = 4800;
    c.held = 900;
    c.page_or_end = 6;
    const R::Totals t = R::Take(c);
    CHECK(t.uploads == 300);
    CHECK(t.bytes == 4800);
    CHECK(t.held == 900);
    CHECK(t.runs == 1);
    CHECK(t.page_or_end == 6);
    CHECK(t.crossed == R::kLoggedAlarms + 1);
    CHECK(t.dropped == 5);
    CHECK(t.alarms_total == R::kLoggedAlarms + 2);
    CHECK(t.Alarm());
    // Taken: the window's counts are zero, the total stays.
    const R::Totals again = R::Take(c);
    CHECK(again.uploads == 0);
    CHECK(again.bytes == 0);
    CHECK(again.held == 0);
    CHECK(again.runs == 0);
    CHECK(again.page_or_end == 0);
    CHECK(again.crossed == 0);
    CHECK(again.dropped == 0);
    CHECK(again.alarms_total == R::kLoggedAlarms + 2);
    CHECK_FALSE(again.Alarm());
    CHECK(R::Totals{.crossed = 1}.Alarm());
    CHECK(R::Totals{.dropped = 1}.Alarm());
}

TEST_CASE("inline_upload_runs: the line", "[inline-upload-runs]") {
    CHECK(std::string(R::ModeName(R::Mode::Word)) == "word");
    CHECK(std::string(R::ModeName(R::Mode::Run)) == "run");
    const R::Totals t{.uploads = 2000, .bytes = 64000, .held = 6000, .runs = 2000, .page_or_end = 40, .crossed = 0,
                      .dropped = 0, .alarms_total = 3};
    CHECK(R::Format(t, 2.0, R::Mode::Run) ==
          "Inline upload runs (inline_upload_runs=run): inline uploads 1000/s, 32000 bytes/s; macro words held 3000/s "
          "(uploads not made), runs 1000/s (4.00 words per run), not held at a page or upload end 20/s; runs over two "
          "pages (must be 0) 0, held words dropped (must be 0) 0 in the window, 3 in total");
    const R::Totals alarm{.crossed = 2, .dropped = 7, .alarms_total = 9};
    CHECK(R::Format(alarm, 0.0, R::Mode::Word) ==
          "Inline upload runs (inline_upload_runs=word): inline uploads 0/s, 0 bytes/s; macro words held 0/s (uploads "
          "not made), runs 0/s (0.00 words per run), not held at a page or upload end 0/s; runs over two pages (must "
          "be 0) 2, held words dropped (must be 0) 7 in the window, 9 in total");
}

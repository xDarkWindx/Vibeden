// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/gpu-produced-data-plan.md 15.13 steps 2 to 4 and 6, with 15.15 and 15.17, against the real
// video_core/buffer_cache/gpu_written_registry.h (with the real Common::RangeSet). The buffer cache's own dirty set and
// tracker are stood in for by the list of pieces `apply` receives.

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/buffer_cache/gpu_written_registry.h"

namespace {
using VideoCommon::GpuWrittenPages;
using VideoCommon::GpuWrittenRegistry;
namespace L = VideoCommon::GpuWrittenList;
using u64 = std::uint64_t;
using Ranges = std::vector<std::pair<u64, u64>>;
constexpr u64 Page = 0x1000;

struct Fixture {
    std::unique_ptr<GpuWrittenPages> pages = std::make_unique<GpuWrittenPages>();
    GpuWrittenRegistry registry{*pages};
    Ranges applied; ///< what the cache was told to record as downloadable GPU writes
    // What NoteWrite reported, summed.
    u64 bit_marks{};
    u64 bit_marks_saved{};
    u64 word_adds{};
    u64 word_adds_saved{};

    Fixture() {
        pages->Clear();
    }
    u64 Write(u64 known, u64 known_size, u64 whole, u64 whole_size) {
        const auto written = registry.NoteWrite(known, known_size, whole, whole_size, [this](u64 address, u64 size) {
            applied.emplace_back(address, size);
        });
        (written.bits_marked ? bit_marks : bit_marks_saved) += 1;
        (written.words_added ? word_adds : word_adds_saved) += 1;
        return written.list_pieces;
    }
    u64 Write(u64 address, u64 size) {
        return Write(address, size, address, size);
    }
    Ranges Provenance(u64 address, u64 size) const {
        Ranges out;
        registry.ForEachGpuWritten(address, size, [&](u64 start, u64 end) { out.emplace_back(start, end); });
        return out;
    }
    GpuWrittenRegistry::ListPages Register(u64 device, u64 size) {
        const L::Chunk chunk{0, device, size};
        return registry.RegisterListPages(std::span<const L::Chunk>{&chunk, 1});
    }
};
} // namespace

TEST_CASE("gpu written registry: bits take the whole reach, provenance the known range", "[gpu-written-registry]") {
    Fixture f;
    // A storage binding of 64 KiB with a 4 KiB window.
    f.Write(0x100000, Page, 0x100000, 16 * Page);
    CHECK(f.pages->Test(0x100000));
    CHECK(f.pages->Test(0x100000 + 15 * Page));
    CHECK_FALSE(f.pages->Test(0x100000 + 16 * Page));
    CHECK(f.Provenance(0x100000, 16 * Page) == Ranges{{0x100000, 0x100000 + Page}});
    CHECK(f.applied.empty()); // no list page yet
}

TEST_CASE("gpu written registry: the memo spares an identical range, never a new one", "[gpu-written-registry]") {
    Fixture f;
    f.Write(0x200000, 64);
    f.Write(0x200000, 64);
    CHECK(f.bit_marks == 1);
    CHECK(f.bit_marks_saved == 1);
    CHECK(f.word_adds == 1);
    CHECK(f.word_adds_saved == 1);
    f.Write(0x200040, 64);
    CHECK(f.word_adds == 2);
    CHECK(f.Provenance(0x200000, 0x100) == Ranges{{0x200000, 0x200080}});
    // A range of size zero adds nothing.
    f.Write(0x300000, 0);
    CHECK(f.Provenance(0x300000, Page).empty());
    CHECK_FALSE(f.pages->Test(0x300000));
}

TEST_CASE("gpu written registry: provenance from the first write, before any list page (15.15)", "[gpu-written-registry]") {
    // The bootstrap of 15.15: the write is recorded before the page is known as a list page, and stays.
    Fixture f;
    f.Write(0x400010, 8);
    f.Write(0x400800, 4);
    CHECK(f.Provenance(0x400000, Page) == Ranges{{0x400010, 0x400018}, {0x400800, 0x400804}});
    const auto pages = f.Register(0x400000, 0x20);
    CHECK(pages.new_pages == 1);
    // Registering does not change it, and nothing erases it.
    CHECK(f.Provenance(0x400000, Page) == Ranges{{0x400010, 0x400018}, {0x400800, 0x400804}});
}

TEST_CASE("gpu written registry: a write over a list page is applied whole, every time", "[gpu-written-registry]") {
    Fixture f;
    f.Register(0x500000 + 2 * Page, 8);
    // A storage binding of 4 pages with a window of the first page only: the list page is the third.
    CHECK(f.Write(0x500000, Page, 0x500000, 4 * Page) == 1);
    CHECK(f.applied == Ranges{{0x500000 + 2 * Page, Page}});
    CHECK(f.Provenance(0x500000 + 2 * Page, Page) == Ranges{{0x500000 + 2 * Page, 0x500000 + 3 * Page}});
    // The same binding again: the memo spares the bits and the known Add, never the list effects (15.13 step 2).
    CHECK(f.Write(0x500000, Page, 0x500000, 4 * Page) == 1);
    CHECK(f.applied.size() == 2);
    CHECK(f.bit_marks_saved == 1);
    // A write that does not cross a list page applies nothing.
    CHECK(f.Write(0x500000 + 8 * Page, 64) == 0);
    CHECK(f.applied.size() == 2);
    // Two list pages under one write: two pieces, clipped to the write.
    f.Register(0x500000 + 3 * Page, 4);
    f.applied.clear();
    CHECK(f.Write(0x500000 + 2 * Page + 0x800, 0x1000) == 1); // inside the merged range of pages 2 and 3
    CHECK(f.applied == Ranges{{0x500000 + 2 * Page + 0x800, 0x1000}});
}

TEST_CASE("gpu written registry: the fourth limit, a list page first read with bytes past a window",
          "[gpu-written-registry]") {
    Fixture f;
    f.Write(0x600000, Page, 0x600000, 8 * Page); // window: first page; past it: pages 1 to 7
    const auto inside = f.Register(0x600000 + 0x10, 8);
    CHECK(inside.new_pages == 1);
    CHECK(inside.past_window_pages == 0);
    const auto past = f.Register(0x600000 + 5 * Page + 0x10, 8);
    CHECK(past.new_pages == 1);
    CHECK(past.past_window_pages == 1);
    CHECK(past.first_past_window_page == 0x600000 + 5 * Page);
    // Once per page: the second read of the same page finds nothing new.
    const auto again = f.Register(0x600000 + 5 * Page + 0x20, 8);
    CHECK(again.new_pages == 0);
    CHECK(again.past_window_pages == 0);
    // A write that knows its whole reach (no window) leaves nothing past it.
    f.Write(0x700000, 2 * Page);
    CHECK(f.Register(0x700000 + Page, 4).past_window_pages == 0);
    // Past the window on the left side too (a known range that starts inside the binding).
    f.Write(0x800000 + 3 * Page, Page, 0x800000, 4 * Page);
    CHECK(f.Register(0x800000, 4).past_window_pages == 1);
    CHECK(f.Register(0x800000 + 3 * Page, 4).past_window_pages == 0);
}

TEST_CASE("gpu written registry: register pages of a chunk list", "[gpu-written-registry]") {
    Fixture f;
    const L::Chunk chunks[] = {
        {0, 0x900000 + Page - 8, 8},  // the end of one page
        {8, std::nullopt, Page},       // unmapped: skipped
        {8 + Page, 0x900000 + 5 * Page, 2 * Page + 4}, // three pages
    };
    const auto result = f.registry.RegisterListPages(chunks);
    CHECK(result.new_pages == 4);
    CHECK(f.registry.KnownListPages() == 4);
    CHECK(f.registry.IsListPage(0x900000));
    CHECK_FALSE(f.registry.IsListPage(0x900000 + Page));
    CHECK(f.registry.IsListPage(0x900000 + 5 * Page));
    CHECK(f.registry.IsListPage(0x900000 + 7 * Page + 3));
    CHECK_FALSE(f.registry.IsListPage(0x900000 + 8 * Page));
}

TEST_CASE("gpu written registry: CPU writes over GPU words, only on known list pages (15.17)", "[gpu-written-registry]") {
    Fixture f;
    f.Write(0xA00100, 16);
    // Before the page is a list page: not counted (the scope 15.17 declares).
    CHECK_FALSE(f.registry.CpuWriteOverListWords(0xA00100, 4));
    f.Register(0xA00000, 8);
    CHECK(f.registry.CpuWriteOverListWords(0xA00100, 4));
    CHECK(f.registry.CpuWriteOverListWords(0xA000F0, 0x14));
    // Bytes of the list page the GPU did not write.
    CHECK_FALSE(f.registry.CpuWriteOverListWords(0xA00200, 4));
    // GPU words outside any list page.
    f.Write(0xB00000, 16);
    CHECK_FALSE(f.registry.CpuWriteOverListWords(0xB00000, 16));
}

TEST_CASE("gpu written registry: what a write reports for the statistics", "[gpu-written-registry]") {
    // 15.9 item 1 and 15.15 step 2: words of the bitmap read, intervals of the provenance.
    Fixture f;
    auto note = [&](u64 known, u64 known_size, u64 whole, u64 whole_size) {
        return f.registry.NoteWrite(known, known_size, whole, whole_size, [](u64, u64) {});
    };
    const auto first = note(0xD00000, Page, 0xD00000, 128 * Page); // 128 pages from a word border: two words
    CHECK(first.bits_marked);
    CHECK(first.bit_words == 2);
    CHECK(first.words_added);
    const auto again = note(0xD00000, Page, 0xD00000, 128 * Page);
    CHECK_FALSE(again.bits_marked);
    CHECK(again.bit_words == 0);
    CHECK_FALSE(again.words_added);
    CHECK(f.registry.ProvenanceIntervals() == 1);
    note(0xE00000, 16, 0xE00000, 16);
    CHECK(f.registry.ProvenanceIntervals() == 2);
    note(0xD00000 + Page, 16, 0xD00000 + Page, 16); // touches the first: joined
    CHECK(f.registry.ProvenanceIntervals() == 2);
}

TEST_CASE("gpu written registry: Clear forgets the session", "[gpu-written-registry]") {
    Fixture f;
    f.Write(0xC00000, Page, 0xC00000, 4 * Page);
    f.Register(0xC00000, 8);
    f.registry.Clear();
    f.bit_marks = f.bit_marks_saved = f.word_adds = f.word_adds_saved = 0;
    CHECK(f.Provenance(0xC00000, 4 * Page).empty());
    CHECK_FALSE(f.registry.IsListPage(0xC00000));
    CHECK_FALSE(f.pages->Test(0xC00000));
    CHECK(f.registry.KnownListPages() == 0);
    // The memos too: the same range is applied again.
    f.Write(0xC00000, Page, 0xC00000, 4 * Page);
    CHECK(f.bit_marks == 1);
    CHECK(f.word_adds == 1);
    CHECK(f.pages->Test(0xC00000 + 3 * Page));
    CHECK(f.Register(0xC00000 + 2 * Page, 4).past_window_pages == 1);
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/gpu-produced-data-plan.md 15.25 (with 15.13, 15.15 and 15.17 where 15.25 does not change them), against the real
// video_core/buffer_cache/gpu_written_registry.h and the real Common::RangeSet. The sequences of 15.21 and 15.24 (tests
// (b) and (c) of 15.25) and of CL-D6 (test (d)) run on a small model of the cache around the real PlanNativeStorageUse,
// the registry and Compose: guest memory, the host buffer, CPU-dirty and GPU-dirty bytes. The model is a stand-in for
// the tracker, the upload (SynchronizeBuffer skips GPU-modified bytes), the download and the held CPU writes.

#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/buffer_cache/gpu_written_registry.h"
#include "video_core/buffer_cache/storage_buffer_size.h"

namespace {
using VideoCommon::GpuWrittenPages;
using VideoCommon::GpuWrittenRegistry;
namespace L = VideoCommon::GpuWrittenList;
using u8 = std::uint8_t;
using u64 = std::uint64_t;
using Ranges = std::vector<std::pair<u64, u64>>;
constexpr u64 Page = 0x1000;

struct Fixture {
    std::unique_ptr<GpuWrittenPages> pages = std::make_unique<GpuWrittenPages>();
    std::unique_ptr<GpuWrittenPages> reach = std::make_unique<GpuWrittenPages>();
    GpuWrittenRegistry registry{*pages, *reach};
    // What NoteWrite reported, summed.
    u64 bit_marks{};
    u64 bit_marks_saved{};
    u64 word_adds{};
    u64 word_adds_saved{};

    Fixture() {
        pages->Clear();
        reach->Clear();
    }
    void Write(u64 address, u64 size) {
        const auto written = registry.NoteWrite(address, size);
        (written.bits_marked ? bit_marks : bit_marks_saved) += 1;
        (written.words_added ? word_adds : word_adds_saved) += 1;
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

/// The cache around one buffer at `Base`, byte by byte (15.25 tests (b) to (d)).
struct Cache {
    static constexpr u64 Base = 0x10000000;
    static constexpr u64 Size = 32 * Page;
    Fixture f;
    std::vector<u8> guest = std::vector<u8>(Size);
    std::vector<u8> host = std::vector<u8>(Size);
    std::vector<bool> cpu_dirty = std::vector<bool>(Size); ///< the CPU wrote it, not uploaded yet
    std::vector<bool> gpu_dirty = std::vector<bool>(Size); ///< recorded as written by the GPU, not downloaded yet
    std::vector<std::pair<u64, u64>> held;                 ///< CPU writes whose notice is held
    VideoCommon::FarSyncRecord far_sync;
    u64 frame = 1;

    static u64 At(u64 address) {
        REQUIRE(address >= Base);
        REQUIRE(address < Base + Size);
        return address - Base;
    }
    bool GpuDirty(u64 address, u64 size) const {
        for (u64 i = 0; i < size; ++i) {
            if (gpu_dirty[address - Base + i]) {
                return true;
            }
        }
        return false;
    }
    /// A CPU write. Over GPU-modified bytes the notice is held (OnCPUWrite answers true) until ApplyHeld; otherwise it
    /// is applied at once (WriteMemory: the bytes become CPU-dirty).
    void CpuWrite(u64 address, std::initializer_list<u8> bytes) {
        const bool hold = GpuDirty(address, bytes.size());
        u64 i = 0;
        for (u8 b : bytes) {
            guest[At(address + i)] = b;
            if (!hold) {
                cpu_dirty[At(address + i)] = true;
            }
            ++i;
        }
        if (hold) {
            held.emplace_back(address, bytes.size());
        }
    }
    /// InvalidateGPUCache: the held notices are applied (CachedWriteMemory over GPU-modified bytes uploads them now).
    void ApplyHeld() {
        for (const auto& [address, size] : held) {
            for (u64 i = 0; i < size; ++i) {
                host[At(address + i)] = guest[At(address + i)];
                gpu_dirty[At(address + i)] = false;
                cpu_dirty[At(address + i)] = false;
            }
        }
        held.clear();
    }
    /// SynchronizeBuffer: CPU-dirty bytes go to the host, except GPU-modified ones (buffer_cache.h skips them).
    void Upload(u64 address, u64 size) {
        for (u64 i = 0; i < size; ++i) {
            const u64 at = At(address + i);
            if (cpu_dirty[at] && !gpu_dirty[at]) {
                host[at] = guest[at];
                cpu_dirty[at] = false;
            }
        }
    }
    /// A download (a CPU read, the flush of a positive entry): GPU-modified bytes go to guest memory.
    void Download(u64 address, u64 size) {
        for (u64 i = 0; i < size; ++i) {
            const u64 at = At(address + i);
            if (gpu_dirty[at]) {
                guest[at] = host[at];
                gpu_dirty[at] = false;
            }
        }
    }
    /// One use of a written storage binding at Base: the real PlanNativeStorageUse, the synchronization it asks for,
    /// the shader's writes, then the mark (dirty set and registry), as SynchronizeAndMarkStorageBinding.
    void Use(u64 size, u64 mark, u64 sync, std::vector<std::pair<u64, u8>> shader_writes = {}) {
        const auto use = VideoCommon::PlanNativeStorageUse(static_cast<std::uint32_t>(size),
                                                            static_cast<std::uint32_t>(mark),
                                                            static_cast<std::uint32_t>(sync), 0, frame, far_sync, true);
        Upload(Base, use.sync_now);
        if (use.sync_rest_size != 0) {
            Upload(Base + use.sync_now, use.sync_rest_size);
        }
        for (const auto& [offset, value] : shader_writes) {
            host[At(Base + offset)] = value;
        }
        for (u64 i = 0; i < use.mark; ++i) {
            gpu_dirty[At(Base + i)] = true;
        }
        f.Write(Base, use.mark);
        f.registry.NoteReach(Base, size);
    }
    std::vector<u8> Snapshot(u64 address, u64 size) const {
        return {guest.begin() + static_cast<std::ptrdiff_t>(address - Base),
                guest.begin() + static_cast<std::ptrdiff_t>(address - Base + size)};
    }
    /// The positive path: list pages, the download, the composition (BufferCache::ReadGpuWrittenList).
    std::vector<u8> Read(u64 address, u64 size, const std::vector<u8>& submitted) {
        const L::Chunk chunk{0, address, size};
        f.registry.RegisterListPages(std::span<const L::Chunk>{&chunk, 1});
        Download(address, size);
        std::vector<u8> out(size);
        L::Compose(
            out, submitted, std::span<const L::Chunk>{&chunk, 1},
            [this](u64 a, u64 s, auto&& func) { f.registry.ForEachGpuWritten(a, s, func); },
            [this](u64 a, u8* d, u64 s) {
                for (u64 i = 0; i < s; ++i) {
                    d[i] = guest[At(a + i)];
                }
            });
        return out;
    }
};
} // namespace

TEST_CASE("gpu written registry: bits and provenance take the mark, and only it (15.25 item 1)",
          "[gpu-written-registry]") {
    Fixture f;
    // A written storage binding of 16 pages that marks its first page: the cache hands over the mark alone.
    f.Write(0x100000, Page);
    CHECK(f.pages->Test(0x100000));
    CHECK_FALSE(f.pages->Test(0x100000 + Page));
    CHECK_FALSE(f.pages->Any(0x100000 + Page, 15 * Page));
    CHECK(f.Provenance(0x100000, 16 * Page) == Ranges{{0x100000, 0x100000 + Page}});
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
    // Same address, a larger mark: a new range, its bits and provenance cover all of it.
    f.Write(0x600000, Page);
    f.Write(0x600000, 3 * Page);
    CHECK(f.pages->Test(0x600000 + 2 * Page));
    CHECK(f.Provenance(0x600000, 4 * Page) == Ranges{{0x600000, 0x600000 + 3 * Page}});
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

TEST_CASE("gpu written registry: a write over a list page adds only its mark (15.25 item 1)", "[gpu-written-registry]") {
    // The application of a binding's whole reach to list pages is gone: a list page in the reach of a binding that marks
    // another page gets no bit and no provenance from it.
    Fixture f;
    f.Register(0x500000 + 2 * Page, 8);
    f.Write(0x500000, Page);
    CHECK(f.Provenance(0x500000 + 2 * Page, Page).empty());
    CHECK_FALSE(f.pages->Test(0x500000 + 2 * Page));
    // A mark that covers the list page adds it, as any other range.
    f.Write(0x500000 + 2 * Page + 0x10, 8);
    CHECK(f.Provenance(0x500000 + 2 * Page, Page) == Ranges{{0x500000 + 2 * Page + 0x10, 0x500000 + 2 * Page + 0x18}});
}

TEST_CASE("gpu written registry: register pages of a chunk list", "[gpu-written-registry]") {
    Fixture f;
    const L::Chunk chunks[] = {
        {0, 0x900000 + Page - 8, 8},                    // the end of one page
        {8, std::nullopt, Page},                        // unmapped: skipped
        {8 + Page, 0x900000 + 5 * Page, 2 * Page + 4},  // three pages
    };
    const auto result = f.registry.RegisterListPages(chunks);
    CHECK(result.new_pages == 4);
    CHECK(f.registry.KnownListPages() == 4);
    CHECK(f.registry.IsListPage(0x900000));
    CHECK_FALSE(f.registry.IsListPage(0x900000 + Page));
    CHECK(f.registry.IsListPage(0x900000 + 5 * Page));
    CHECK(f.registry.IsListPage(0x900000 + 7 * Page + 3));
    CHECK_FALSE(f.registry.IsListPage(0x900000 + 8 * Page));
    // Registered again: nothing new.
    CHECK(f.registry.RegisterListPages(chunks).new_pages == 0);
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
    const auto first = f.registry.NoteWrite(0xD00000, 128 * Page); // 128 pages from a word border: two words
    CHECK(first.bits_marked);
    CHECK(first.bit_words == 2);
    CHECK(first.words_added);
    const auto again = f.registry.NoteWrite(0xD00000, 128 * Page);
    CHECK_FALSE(again.bits_marked);
    CHECK(again.bit_words == 0);
    CHECK_FALSE(again.words_added);
    CHECK(f.registry.ProvenanceIntervals() == 1);
    f.registry.NoteWrite(0xF00000, 16);
    CHECK(f.registry.ProvenanceIntervals() == 2);
    f.registry.NoteWrite(0xD00000 + 128 * Page, 16); // touches the first: joined
    CHECK(f.registry.ProvenanceIntervals() == 2);
}

TEST_CASE("gpu written registry: Clear forgets the session", "[gpu-written-registry]") {
    Fixture f;
    f.Write(0xC00000, Page);
    f.Register(0xC00000, 8);
    f.registry.Clear();
    f.bit_marks = f.bit_marks_saved = f.word_adds = f.word_adds_saved = 0;
    CHECK(f.Provenance(0xC00000, 4 * Page).empty());
    CHECK_FALSE(f.registry.IsListPage(0xC00000));
    CHECK_FALSE(f.pages->Test(0xC00000));
    CHECK(f.registry.KnownListPages() == 0);
    // The memos too: the same range is applied again.
    f.Write(0xC00000, Page);
    CHECK(f.bit_marks == 1);
    CHECK(f.word_adds == 1);
    CHECK(f.pages->Test(0xC00000));
    // And the reach.
    f.registry.NoteReach(0xC00000, 4 * Page);
    f.registry.Clear();
    CHECK_FALSE(f.reach->Any(0xC00000, 4 * Page));
    CHECK(f.registry.NoteReach(0xC00000, 4 * Page).marked);
}

TEST_CASE("gpu written registry: the reach observes, memoized, never bits nor provenance (15.25 item 3)",
          "[gpu-written-registry]") {
    Fixture f;
    const auto first = f.registry.NoteReach(0xE00000, 128 * Page);
    CHECK(first.marked);
    CHECK(first.words == 2);
    CHECK(f.reach->Test(0xE00000 + 127 * Page));
    CHECK_FALSE(f.pages->Any(0xE00000, 128 * Page));
    CHECK(f.Provenance(0xE00000, 128 * Page).empty());
    const auto again = f.registry.NoteReach(0xE00000, 128 * Page);
    CHECK_FALSE(again.marked);
    CHECK(again.words == 0);
    CHECK(f.registry.NoteReach(0xE00000, 129 * Page).marked);
}

TEST_CASE("gpu written registry: a reach larger than the mark, entries only in the reach are counted (test (a))",
          "[gpu-written-registry]") {
    // 15.25 test (a) with 15.27 (CL-D9), on the real bits: a binding of 16 pages that marks 8. An entry in page 9 is not
    // positive and is counted; an entry with a page in the mark is positive; a mixed entry (a written page and a page
    // only in the reach) is positive and not counted, as the counter's text says.
    Cache c;
    c.Use(16 * Page, 8 * Page, 8 * Page);
    const auto translate = [](u64 at) -> std::optional<u64> { return at; }; // identity: GPU address = device address
    const auto classify = [&](u64 address, u64 size) {
        return L::ClassifyEntry(address, size, translate, *c.f.pages, *c.f.reach);
    };
    const auto only_reach = classify(Cache::Base + 9 * Page + 0x10, 0x20);
    CHECK_FALSE(only_reach.written);
    REQUIRE(only_reach.reach_page.has_value());
    CHECK(*only_reach.reach_page == Cache::Base + 9 * Page);
    const auto in_mark = classify(Cache::Base + 2 * Page, 0x20);
    CHECK(in_mark.written);
    CHECK_FALSE(in_mark.reach_page.has_value());
    const auto mixed = classify(Cache::Base + 8 * Page - 0x10, 0x20); // page 7 written, page 8 only in the reach
    CHECK(mixed.written);
    CHECK_FALSE(mixed.reach_page.has_value());
    const auto outside = classify(Cache::Base + 20 * Page, 0x20);
    CHECK_FALSE(outside.written);
    CHECK_FALSE(outside.reach_page.has_value());
    // Two pages, the first outside everything, the second only in the reach (not contiguous in the device space).
    const auto split = L::ClassifyEntry(
        0x7000000 + Page - 0x10, 0x20,
        [](u64 at) -> std::optional<u64> {
            return at < 0x7000000 + Page ? Cache::Base + 30 * Page + (at - 0x7000000) : Cache::Base + 9 * Page + (at - 0x7001000);
        },
        *c.f.pages, *c.f.reach);
    CHECK_FALSE(split.written);
    REQUIRE(split.reach_page.has_value());
    CHECK(*split.reach_page == Cache::Base + 9 * Page);
    // Not mapped: neither.
    const auto unmapped = L::ClassifyEntry(Cache::Base + 9 * Page, 0x20, [](u64) -> std::optional<u64> { return {}; },
                                           *c.f.pages, *c.f.reach);
    CHECK_FALSE(unmapped.written);
    CHECK_FALSE(unmapped.reach_page.has_value());
}

TEST_CASE("gpu written registry: 15.24, a mark past the sync window after a CPU write (test (b))",
          "[gpu-written-registry]") {
    // Mark 16 pages, synchronization 8; the command at +9 pages. A positive read downloaded it before; the CPU writes A1
    // there, not held (the bytes are clean), before the submission; the same binding is used again in the same frame
    // (FarSyncRecord already covered its rest). The second mark must not download A0 over A1.
    for (const u64 sync : {8 * Page, 16 * Page}) {
        for (const u64 mark : {16 * Page, 8 * Page}) {
            INFO("mark " << mark / Page << " pages, sync " << sync / Page << " pages");
            Cache c;
            const u64 command = Cache::Base + 9 * Page;
            c.guest[command - Cache::Base] = 0xA0;
            c.cpu_dirty[command - Cache::Base] = true;
            c.Use(16 * Page, mark, sync);
            c.Download(command, 4);
            REQUIRE(c.guest[command - Cache::Base] == 0xA0);
            c.CpuWrite(command, {0xA1});
            REQUIRE(c.held.empty());
            const auto submitted = c.Snapshot(command, 4);
            c.Use(16 * Page, mark, sync);
            CHECK(c.Read(command, 4, submitted)[0] == 0xA1);
        }
    }
}

TEST_CASE("gpu written registry: 15.21, a list page past the mark keeps the submitted words (test (c))",
          "[gpu-written-registry]") {
    // Binding of 16 pages, mark and synchronization of 8; the command page at +9 pages, read as a list page before. The
    // CPU writes A1 before the submission, the binding is used again: past the mark nothing marks the command, so no
    // bit, no provenance and no download of A0 (15.25 items 1 and 3).
    Cache c;
    const u64 command = Cache::Base + 9 * Page;
    c.guest[command - Cache::Base] = 0xA0;
    c.cpu_dirty[command - Cache::Base] = true;
    c.Use(16 * Page, 8 * Page, 8 * Page);
    c.f.Register(command, 4);
    c.CpuWrite(command, {0xA1});
    const auto submitted = c.Snapshot(command, 4);
    c.Use(16 * Page, 8 * Page, 8 * Page);
    CHECK_FALSE(c.f.pages->Any(command, 4)); // the entry is not positive at all
    CHECK(c.f.Provenance(command, 4).empty());
    CHECK(c.Read(command, 4, submitted)[0] == 0xA1);
}

TEST_CASE("gpu written registry: CL-D6, a held CPU word next to GPU words, applied before a later GPU write (test (d))",
          "[gpu-written-registry]") {
    // One page marked by a binding; the GPU writes word 0 (G1). The CPU writes word 1 (C1) while the page is GPU-modified:
    // the notice is held. The page is already a list page, so the reuse counter sees it. The notice is applied before
    // the positive read; the entry is submitted with C1; a later GPU write (before the cut) puts G2 in word 0. The read
    // takes G2 in word 0, C1 in word 1 and leaves the neighbours as submitted.
    Cache c;
    const u64 page = Cache::Base;
    for (u64 i = 0; i < 16; ++i) {
        c.guest[i] = c.host[i] = static_cast<u8>(0x10 + i);
    }
    c.f.Register(page, 16);
    c.Use(16 * Page, Page, 8 * Page, {{0, 0x61}}); // G1 in byte 0
    c.CpuWrite(page + 4, {0xC1});
    REQUIRE(c.held.size() == 1);
    CHECK(c.f.registry.CpuWriteOverListWords(page + 4, 1)); // held reuse is counted
    c.ApplyHeld();
    const auto submitted = c.Snapshot(page, 16);
    REQUIRE(submitted[4] == 0xC1);
    c.Use(16 * Page, Page, 8 * Page, {{0, 0x62}}); // G2 in byte 0, after the notice
    const auto words = c.Read(page, 16, submitted);
    CHECK(words[0] == 0x62);
    CHECK(words[4] == 0xC1);
    for (u64 i : {1, 2, 3, 5, 8, 15}) {
        INFO("byte " << i);
        CHECK(words[i] == static_cast<u8>(0x10 + i));
    }
}

TEST_CASE("gpu written registry: CL-B2 kept, a download does not erase the provenance (test (e))",
          "[gpu-written-registry]") {
    // A0 submitted; the GPU writes A1 under a mark; a CPU read downloads it; the positive read still takes A1.
    Cache c;
    const u64 command = Cache::Base + 2 * Page;
    c.guest[command - Cache::Base] = c.host[command - Cache::Base] = 0xA0;
    const auto submitted = c.Snapshot(command, 4);
    c.Use(16 * Page, 8 * Page, 8 * Page, {{2 * Page, 0xA1}});
    c.Download(command, 4);
    REQUIRE_FALSE(c.GpuDirty(command, 4));
    CHECK(c.Read(command, 4, submitted)[0] == 0xA1);
}

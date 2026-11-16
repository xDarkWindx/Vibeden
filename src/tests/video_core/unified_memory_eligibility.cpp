// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/unified-memory-plan.md 4.2 (UM-1): video_core/unified_memory_eligibility.h, the decision, the per-page table and
// the line the emulator logs. Run by tools/frame-stats-harness (-O2, ThreadSanitizer, ASan+UBSan) and its
// unified-memory-mutants.py.

#include <cstdint>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "video_core/unified_memory_eligibility.h"

namespace {
namespace U = VideoCommon::UnifiedMemory;
using Reason = U::Reason;
using Kind = U::Kind;
constexpr std::size_t Cells = 64;
using State = U::State<Cells>;

constexpr std::uint64_t Page = 4096;

U::Binding Good(Kind kind = Kind::FastUniform) {
    U::Binding binding;
    binding.kind = kind;
    binding.has_buffer = true;
    binding.device_addr = 0x10000;
    binding.size = 256;
    binding.backing_offset = 0x20000;
    binding.contiguous = true;
    binding.gpu_modified = false;
    binding.min_alignment = 64;
    return binding;
}

constexpr auto NoRisk = [] { return false; };
constexpr auto Risk = [] { return true; };

bool Contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("UM-1: a binding with everything in order is eligible", "[um-eligibility]") {
    CHECK(U::Decide(Good(), NoRisk) == Reason::Eligible);
    for (const Kind kind : {Kind::CachedUniform, Kind::Vertex, Kind::Index, Kind::Storage, Kind::NativeStorage}) {
        CHECK(U::Decide(Good(kind), NoRisk) == Reason::Eligible);
    }
}

TEST_CASE("UM-1: reason 1, no buffer or no size", "[um-eligibility]") {
    U::Binding no_buffer = Good();
    no_buffer.has_buffer = false;
    CHECK(U::Decide(no_buffer, NoRisk) == Reason::NoBuffer);
    U::Binding no_size = Good();
    no_size.size = 0;
    CHECK(U::Decide(no_size, NoRisk) == Reason::NoBuffer);
}

TEST_CASE("UM-1: reason 2, not contiguous or across the border of a 1 GiB block", "[um-eligibility]") {
    U::Binding split = Good();
    split.contiguous = false;
    CHECK(U::Decide(split, NoRisk) == Reason::NotContiguous);
    U::Binding across = Good();
    across.backing_offset = U::BlockBytes - 128; // 256 bytes: 128 on each side
    CHECK(U::Decide(across, NoRisk) == Reason::NotContiguous);
    U::Binding ends_at_border = Good();
    ends_at_border.backing_offset = U::BlockBytes - 256; // the last byte is the last of the block
    CHECK(U::Decide(ends_at_border, NoRisk) == Reason::Eligible);
    U::Binding starts_at_border = Good();
    starts_at_border.backing_offset = U::BlockBytes;
    CHECK(U::Decide(starts_at_border, NoRisk) == Reason::Eligible);
    U::Binding second_border = Good();
    second_border.backing_offset = 2 * U::BlockBytes - 1;
    CHECK(U::Decide(second_border, NoRisk) == Reason::NotContiguous);
}

TEST_CASE("UM-1: reason 3, a page modified by the GPU", "[um-eligibility]") {
    U::Binding modified = Good();
    modified.gpu_modified = true;
    CHECK(U::Decide(modified, NoRisk) == Reason::GpuModified);
}

TEST_CASE("UM-1: reason 4, the offset against the device minimum, for uniform and storage only", "[um-eligibility]") {
    for (const Kind kind : {Kind::FastUniform, Kind::CachedUniform, Kind::Storage, Kind::NativeStorage}) {
        U::Binding binding = Good(kind);
        binding.backing_offset = 0x20000 + 16;
        CHECK(U::Decide(binding, NoRisk) == Reason::Misaligned);
        binding.backing_offset = 0x20000 + 64;
        CHECK(U::Decide(binding, NoRisk) == Reason::Eligible);
    }
    for (const Kind kind : {Kind::Vertex, Kind::Index}) {
        U::Binding binding = Good(kind);
        binding.backing_offset = 0x20000 + 4;
        CHECK(U::Decide(binding, NoRisk) == Reason::Eligible);
    }
    U::Binding no_minimum = Good();
    no_minimum.backing_offset = 0x20000 + 1;
    no_minimum.min_alignment = 1;
    CHECK(U::Decide(no_minimum, NoRisk) == Reason::Eligible);
    no_minimum.min_alignment = 0;
    CHECK(U::Decide(no_minimum, NoRisk) == Reason::Eligible);
}

TEST_CASE("UM-1: reason 5, the page table says risk", "[um-eligibility]") {
    CHECK(U::Decide(Good(), Risk) == Reason::H3Risk);
}

TEST_CASE("UM-1: the first reason wins, in the order of the plan", "[um-eligibility]") {
    // Everything wrong at once: reason 1.
    U::Binding all_wrong = Good();
    all_wrong.has_buffer = false;
    all_wrong.contiguous = false;
    all_wrong.gpu_modified = true;
    all_wrong.backing_offset = 0x20000 + 1;
    CHECK(U::Decide(all_wrong, Risk) == Reason::NoBuffer);
    all_wrong.has_buffer = true;
    CHECK(U::Decide(all_wrong, Risk) == Reason::NotContiguous);
    all_wrong.contiguous = true;
    CHECK(U::Decide(all_wrong, Risk) == Reason::GpuModified);
    all_wrong.gpu_modified = false;
    CHECK(U::Decide(all_wrong, Risk) == Reason::Misaligned);
    all_wrong.backing_offset = 0x20000;
    CHECK(U::Decide(all_wrong, Risk) == Reason::H3Risk);
}

TEST_CASE("UM-1: the page table is asked only when reasons 1 to 4 pass", "[um-eligibility]") {
    int asked = 0;
    const auto counting = [&] {
        ++asked;
        return false;
    };
    U::Binding binding = Good();
    binding.gpu_modified = true;
    (void)U::Decide(binding, counting);
    CHECK(asked == 0);
    binding.gpu_modified = false;
    (void)U::Decide(binding, counting);
    CHECK(asked == 1);
}

TEST_CASE("UM-1: a write by command after an eligible use in the same frame is risk, in an older frame it is not",
          "[um-eligibility]") {
    State state;
    U::Binding use = Good();
    CHECK(state.Note(use, 10) == Reason::Eligible);
    state.NoteCommandWrite(use.device_addr + 8, 4, 10); // same frame, after the use
    CHECK(state.Note(use, 10) == Reason::H3Risk);
    CHECK(state.Note(use, 11) == Reason::Eligible); // the next frame starts clean
    state.NoteCommandWrite(use.device_addr, 4, 10); // a write stamped with an old frame again
    CHECK(state.Note(use, 11) == Reason::Eligible);
    // A use of frame 11, a write in frame 12 before any use of 12: the use is older than the write's frame.
    state.NoteCommandWrite(use.device_addr, 4, 12);
    CHECK(state.Note(use, 12) == Reason::Eligible);
}

TEST_CASE("UM-1: frame 0 is a frame like another, and a binding without buffer leaves no use behind", "[um-eligibility]") {
    State state;
    U::Binding use = Good();
    CHECK(state.Note(use, 0) == Reason::Eligible); // a fresh cell has no risk in any frame
    U::Binding none = Good(Kind::Vertex);
    none.device_addr = 0x70000;
    none.has_buffer = false;
    CHECK(state.Note(none, 0) == Reason::NoBuffer);
    state.NoteCommandWrite(none.device_addr + Cells * Page, 4, 0); // the same cell, another page
    const auto totals = state.Take();
    CHECK(totals.writes_on_used == 0);
    CHECK(totals.write_collisions == 0);
}

TEST_CASE("UM-1: a write before the use, or on another page, is no risk", "[um-eligibility]") {
    State state;
    U::Binding use = Good();
    state.NoteCommandWrite(use.device_addr, 4, 5); // before any use
    CHECK(state.Note(use, 5) == Reason::Eligible);
    state.NoteCommandWrite(use.device_addr + Page, 4, 5); // the next page
    CHECK(state.Note(use, 5) == Reason::Eligible);
    state.NoteCommandWrite(use.device_addr + 3 * Page, 4, 5); // another page, another cell
    CHECK(state.Note(use, 5) == Reason::Eligible);
}

TEST_CASE("UM-1: an ineligible use does not make the write a risk", "[um-eligibility]") {
    State state;
    U::Binding use = Good();
    use.gpu_modified = true; // reason 3: not an eligible binding
    CHECK(state.Note(use, 3) == Reason::GpuModified);
    state.NoteCommandWrite(use.device_addr, 4, 3);
    use.gpu_modified = false;
    CHECK(state.Note(use, 3) == Reason::Eligible);
}

TEST_CASE("UM-1: a write that spans pages looks at each, a binding that spans pages is at risk through any", "[um-eligibility]") {
    State state;
    U::Binding use = Good(Kind::Vertex);
    use.device_addr = 0x40000 + 3 * Page;
    use.size = 4 * Page; // pages 3 to 6 of 0x40
    CHECK(state.Note(use, 2) == Reason::Eligible);
    // A write on the last page of the binding only.
    state.NoteCommandWrite(0x40000 + 6 * Page + 100, 16, 2);
    CHECK(state.Note(use, 2) == Reason::H3Risk);
    // A binding on the first page only is not touched by it.
    U::Binding first_page = use;
    first_page.size = 100;
    CHECK(state.Note(first_page, 2) == Reason::Eligible);
}

TEST_CASE("UM-1: a collision of two pages in a cell counts as risk, and says so", "[um-eligibility]") {
    State state;
    U::Binding a = Good();
    U::Binding b = Good();
    b.device_addr = a.device_addr + Cells * Page; // the same cell
    CHECK(state.Note(a, 7) == Reason::Eligible);
    // A write to b, which has no use: its cell holds a, used in this frame: doubt, counted as risk.
    state.NoteCommandWrite(b.device_addr, 4, 7);
    const auto totals = state.Take();
    CHECK(totals.writes == 1);
    CHECK(totals.writes_on_used == 1);
    CHECK(totals.write_collisions == 1);
    // The doubt reaches a binding of the cell in that frame, not the next frame.
    CHECK(state.Note(a, 7) == Reason::H3Risk);
    CHECK(state.Note(a, 8) == Reason::Eligible);
}

TEST_CASE("UM-1: a collision with a use of an older frame is no doubt", "[um-eligibility]") {
    State state;
    U::Binding a = Good();
    U::Binding b = Good();
    b.device_addr = a.device_addr + Cells * Page;
    (void)state.Note(a, 7);
    state.NoteCommandWrite(b.device_addr, 4, 8);
    const auto totals = state.Take();
    CHECK(totals.writes_on_used == 0);
    CHECK(totals.write_collisions == 0);
    CHECK(state.Note(a, 8) == Reason::Eligible);
}

TEST_CASE("UM-1: the doubt of a cell survives the page that takes the cell", "[um-eligibility]") {
    State state;
    U::Binding a = Good();
    U::Binding b = Good();
    b.device_addr = a.device_addr + Cells * Page;
    (void)state.Note(a, 4);
    state.NoteCommandWrite(a.device_addr, 4, 4); // risk on a's cell
    (void)state.Note(b, 5);                      // another frame: b takes the cell
    CHECK(state.Note(b, 4) == Reason::H3Risk);   // a frame-4 binding on the cell still sees the doubt
}

TEST_CASE("UM-1: writes on a page bound as uniform in the same frame, uniform or not eligible", "[um-eligibility]") {
    State state;
    U::Binding uniform = Good(Kind::CachedUniform);
    uniform.gpu_modified = true; // not eligible, but bound as uniform
    (void)state.Note(uniform, 1);
    U::Binding vertex = Good(Kind::Vertex);
    vertex.device_addr = 0x80000;
    (void)state.Note(vertex, 1);
    state.NoteCommandWrite(uniform.device_addr, 4, 1);
    state.NoteCommandWrite(vertex.device_addr, 4, 1);
    state.NoteCommandWrite(uniform.device_addr, 4, 2); // another frame
    const auto totals = state.Take();
    CHECK(totals.writes == 3);
    CHECK(totals.writes_on_uniform == 1);
    CHECK(totals.writes_on_used == 1); // the vertex page
}

TEST_CASE("UM-1: distinct pages bound as uniform per frame, counted once per frame", "[um-eligibility]") {
    State state;
    U::Binding a = Good(Kind::FastUniform);
    U::Binding b = Good(Kind::CachedUniform);
    b.device_addr = a.device_addr + Page;
    (void)state.Note(a, 1);
    (void)state.Note(a, 1);
    (void)state.Note(b, 1);
    (void)state.Note(a, 2);
    U::Binding vertex = Good(Kind::Vertex);
    vertex.device_addr = 0x90000;
    (void)state.Note(vertex, 2);
    const auto totals = state.Take();
    CHECK(totals.distinct_uniform_pages == 3);
    CHECK(totals.frames == 2);
}

TEST_CASE("UM-1: bindings and bytes by kind and by first reason, and the offsets against 16, 64 and 256", "[um-eligibility]") {
    State state;
    U::Binding ok = Good(Kind::Storage);
    ok.backing_offset = 256;
    (void)state.Note(ok, 1);
    U::Binding off64 = Good(Kind::Storage);
    off64.backing_offset = 64; // aligned to 16 and 64, not to 256
    off64.min_alignment = 256;
    (void)state.Note(off64, 1);
    U::Binding off4 = Good(Kind::Storage);
    off4.backing_offset = 4;
    off4.size = 100;
    (void)state.Note(off4, 1);
    U::Binding no_buffer = Good(Kind::Storage);
    no_buffer.has_buffer = false;
    no_buffer.backing_offset = 4; // never looked at
    (void)state.Note(no_buffer, 1);
    U::Binding split = Good(Kind::Storage);
    split.contiguous = false;
    split.backing_offset = 4;
    (void)state.Note(split, 1);
    const auto totals = state.Take();
    const auto& storage = totals.kinds[static_cast<std::size_t>(Kind::Storage)];
    CHECK(storage.bindings == 5);
    CHECK(storage.bytes == 256 * 4 + 100);
    CHECK(storage.by_reason[static_cast<std::size_t>(Reason::Eligible)] == 1);
    CHECK(storage.by_reason[static_cast<std::size_t>(Reason::Misaligned)] == 2);
    CHECK(storage.by_reason[static_cast<std::size_t>(Reason::NoBuffer)] == 1);
    CHECK(storage.by_reason[static_cast<std::size_t>(Reason::NotContiguous)] == 1);
    CHECK(storage.bytes_by_reason[static_cast<std::size_t>(Reason::Misaligned)] == 256 + 100);
    // Past reason 3: ok (256), off64 and off4 only.
    CHECK(storage.unaligned[0] == 1);  // 16: off4
    CHECK(storage.unaligned[1] == 1);  // 64: off4
    CHECK(storage.unaligned[2] == 2);  // 256: off64 and off4
    CHECK(totals.kinds[static_cast<std::size_t>(Kind::Vertex)].bindings == 0);
}

TEST_CASE("UM-1: vertex and index bindings are not counted against the alignments", "[um-eligibility]") {
    State state;
    U::Binding vertex = Good(Kind::Vertex);
    vertex.backing_offset = 4;
    (void)state.Note(vertex, 1);
    const auto totals = state.Take();
    const auto& kind = totals.kinds[static_cast<std::size_t>(Kind::Vertex)];
    CHECK(kind.unaligned[0] == 0);
    CHECK(kind.unaligned[2] == 0);
}

TEST_CASE("UM-1: ranges past the page limit are cut and counted", "[um-eligibility]") {
    State state;
    U::Binding big = Good(Kind::Vertex);
    big.size = (U::MaxPages + 10) * Page;
    big.backing_offset = 0;
    (void)state.Note(big, 1);
    state.NoteCommandWrite(0, (U::MaxPages + 1) * Page, 1);
    state.NoteCommandWrite(0, U::MaxPages * Page, 1); // exactly the limit: not cut
    const auto totals = state.Take();
    CHECK(totals.bindings_truncated == 1);
    CHECK(totals.writes_truncated == 1);
}

TEST_CASE("UM-1: Take empties the counters and keeps the table, Reset empties both", "[um-eligibility]") {
    State state;
    U::Binding use = Good();
    state.SetAlignments(256, 16);
    (void)state.Note(use, 1);
    state.NoteCommandWrite(use.device_addr, 4, 1);
    state.NoteInlineIndex();
    const auto first = state.Take();
    CHECK(first.writes == 1);
    CHECK(first.inline_index_draws == 1);
    const auto second = state.Take();
    CHECK(second.writes == 0);
    CHECK(second.kinds[0].bindings == 0);
    CHECK(second.inline_index_draws == 0);
    CHECK(state.Note(use, 1) == Reason::H3Risk); // the table stayed
    CHECK(state.UniformAlignment() == 256);
    CHECK(state.StorageAlignment() == 16);
    state.Reset();
    CHECK(state.Note(use, 1) == Reason::Eligible);
    CHECK(state.UniformAlignment() == 0);
}

TEST_CASE("UM-1: the line", "[um-eligibility]") {
    State state;
    for (int draw = 0; draw < 2; ++draw) {
        U::Binding uniform = Good(Kind::FastUniform);
        uniform.size = 3014;
        uniform.device_addr = 0x10000 + draw * 0x1000;
        (void)state.Note(uniform, 1);
    }
    U::Binding modified = Good(Kind::FastUniform);
    modified.size = 1000;
    modified.device_addr = 0x30000;
    modified.gpu_modified = true;
    (void)state.Note(modified, 1);
    U::Binding storage = Good(Kind::Storage);
    storage.device_addr = 0x40000;
    storage.backing_offset = 64;
    storage.min_alignment = 256;
    (void)state.Note(storage, 1);
    U::Binding vertex = Good(Kind::Vertex);
    vertex.gpu_modified = true;
    (void)state.Note(vertex, 1);
    state.NoteCommandWrite(0x10000, 4, 1);
    state.NoteCommandWrite(0x11000, 4, 1);
    state.NoteCommandWrite(0x20000, 4, 1); // on no used page
    state.NoteCommandWrite(0x21000, 4, 1);
    state.NoteInlineIndex();
    const auto totals = state.Take();
    const std::string line = U::Format(totals, 2, 2.0, 256, 16);
    CHECK(line.rfind("Unified memory eligibility (UM-1)", 0) == 0);
    CHECK(Contains(line, "fast uniform 1.50 bindings of 3514 B: eligible 66.7% (85.8% of bytes), no buffer 0.0%, not "
                         "contiguous or across a 1 GiB block 0.0%, GPU-modified 33.3%, misaligned 0.0% (past reasons 1 to "
                         "3, not a multiple of 16 B 0.0%, 64 B 0.0%, 256 B 0.0%), H3 risk 0.0%"));
    CHECK(Contains(line, "; storage 0.50 bindings of 128 B: eligible 0.0% (0.0% of bytes), no buffer 0.0%, not contiguous "
                         "or across a 1 GiB block 0.0%, GPU-modified 0.0%, misaligned 100.0% (past reasons 1 to 3, not a "
                         "multiple of 16 B 0.0%, 64 B 0.0%, 256 B 100.0%), H3 risk 0.0%"));
    CHECK(Contains(line, "; vertex 0.50 bindings of 128 B: eligible 0.0% (0.0% of bytes), no buffer 0.0%, not contiguous "
                         "or across a 1 GiB block 0.0%, GPU-modified 100.0%, H3 risk 0.0%"));
    CHECK(Contains(line, "Writes by command"));
    CHECK(Contains(line, ") 2/s, of which on a page bound as uniform in the same frame 1/s, on a page an eligible binding "
                         "used in the same frame (H3) 1/s (of those only by cell collision 0/s)"));
    CHECK(Contains(line, "distinct pages bound as uniform per frame 3.0 over 1 frames"));
    CHECK(Contains(line, "device minimum offset alignment: uniform 256 B, storage 16 B"));
    CHECK(Contains(line, "draws with an inline index buffer (not counted) 1."));
    CHECK(Contains(line, "Interference:"));
}

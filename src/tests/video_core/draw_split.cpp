// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 24.3 (PD-1a): video_core/draw_split.h, the descriptor queue ranges and the dirty flag overlay of a
// draw prepared as pre-step, texture side, buffer side, join. Run by tools/frame-stats-harness (-O2, ThreadSanitizer,
// ASan+UBSan) and its draw-split-mutants.py.

#include <array>
#include <bitset>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/draw_sides.h"
#include "video_core/draw_split.h"

namespace {
namespace D = VideoCommon::DrawSplit;
namespace S = VideoCommon::DrawSides;

using Counts = std::array<D::StageEntries, D::kMaxStages>;

// An entry of the descriptor queue as a test can tell it: the stage and the side that wrote it, and its index.
struct Tag {
    int stage;
    int side; // 0 buffer, 1 texture
    int index;
    bool operator==(const Tag&) const = default;
};

// What the legacy order writes: one cursor, per stage the buffer entries and then the texture entries.
std::vector<Tag> LegacyPayload(const Counts& counts) {
    std::vector<Tag> payload;
    for (int stage = 0; stage < static_cast<int>(D::kMaxStages); ++stage) {
        for (std::uint32_t i = 0; i < counts[stage].buffer; ++i) {
            payload.push_back({stage, 0, static_cast<int>(i)});
        }
        for (std::uint32_t i = 0; i < counts[stage].texture; ++i) {
            payload.push_back({stage, 1, static_cast<int>(i)});
        }
    }
    return payload;
}

// What the split order writes: the texture side for every stage, then the buffer side for every stage, each at the offset
// of its range. The entries start as a stage -1 tag so that an entry nobody wrote shows.
std::vector<Tag> SplitPayload(const Counts& counts, const D::DrawRanges& ranges) {
    std::vector<Tag> payload(ranges.total, Tag{-1, -1, -1});
    for (int stage = 0; stage < static_cast<int>(D::kMaxStages); ++stage) {
        const auto& range = ranges.stage[stage];
        for (std::uint32_t i = 0; i < counts[stage].texture; ++i) {
            payload.at(range.texture_offset + i) = {stage, 1, static_cast<int>(i)};
        }
    }
    for (int stage = 0; stage < static_cast<int>(D::kMaxStages); ++stage) {
        const auto& range = ranges.stage[stage];
        for (std::uint32_t i = 0; i < counts[stage].buffer; ++i) {
            payload.at(range.buffer_offset + i) = {stage, 0, static_cast<int>(i)};
        }
    }
    return payload;
}

using Flags = std::bitset<256>;
} // namespace

TEST_CASE("draw split ranges: a hand-checked layout", "[draw-split]") {
    // Stage 0: 3 buffer + 2 texture entries; stage 1: 1 + 4; stage 2 empty; stage 3: 0 + 1; stage 4: 2 + 0.
    const Counts counts{{{3, 2}, {1, 4}, {0, 0}, {0, 1}, {2, 0}}};
    const auto ranges = D::ComputeRanges(counts);
    CHECK(ranges.stage[0].buffer_offset == 0);
    CHECK(ranges.stage[0].buffer_count == 3);
    CHECK(ranges.stage[0].texture_offset == 3);
    CHECK(ranges.stage[0].texture_count == 2);
    CHECK(ranges.stage[1].buffer_offset == 5);
    CHECK(ranges.stage[1].texture_offset == 6);
    CHECK(ranges.stage[1].texture_count == 4);
    CHECK(ranges.stage[2].buffer_offset == 10);
    CHECK(ranges.stage[2].texture_offset == 10);
    CHECK(ranges.stage[3].buffer_offset == 10);
    CHECK(ranges.stage[3].texture_offset == 10);
    CHECK(ranges.stage[3].texture_count == 1);
    CHECK(ranges.stage[4].buffer_offset == 11);
    CHECK(ranges.stage[4].buffer_count == 2);
    CHECK(ranges.stage[4].texture_offset == 13);
    CHECK(ranges.total == 13);
    CHECK(D::Tiles(ranges, counts));
}

TEST_CASE("draw split ranges: every mix of 1 to 5 stages writes the payload the legacy order writes", "[draw-split]") {
    // Each stage has one of four shapes: absent, buffer only, texture only, both. 4^5 shapes of 1 to 5 stages, with counts of
    // 1 and 3 so that a range of the wrong length shows. The split writer (texture side then buffer side, at the offsets)
    // must leave exactly the payload the legacy cursor leaves: every entry once, in the same place.
    const std::array<std::pair<std::uint32_t, std::uint32_t>, 4> shapes{{{0, 0}, {1, 0}, {0, 3}, {3, 1}}};
    std::size_t checked = 0;
    for (std::size_t code = 0; code < 1024; ++code) {
        Counts counts{};
        std::size_t rest = code;
        for (std::size_t stage = 0; stage < D::kMaxStages; ++stage) {
            const auto& shape = shapes[rest % 4];
            rest /= 4;
            counts[stage] = {shape.first, shape.second};
        }
        const auto ranges = D::ComputeRanges(counts);
        INFO("code " << code);
        REQUIRE(D::Tiles(ranges, counts));
        const auto legacy = LegacyPayload(counts);
        REQUIRE(ranges.total == legacy.size());
        CHECK(SplitPayload(counts, ranges) == legacy);
        ++checked;
    }
    CHECK(checked == 1024);
}

TEST_CASE("draw split ranges: the total is the sum of the counts and each range starts where the last one ends", "[draw-split]") {
    std::mt19937 random{7};
    for (int round = 0; round < 200; ++round) {
        Counts counts{};
        std::uint32_t sum = 0;
        for (auto& stage : counts) {
            stage = {static_cast<std::uint32_t>(random() % 9), static_cast<std::uint32_t>(random() % 9)};
            sum += stage.buffer + stage.texture;
        }
        const auto ranges = D::ComputeRanges(counts);
        CHECK(ranges.total == sum);
        std::uint32_t next = 0;
        for (std::size_t stage = 0; stage < D::kMaxStages; ++stage) {
            CHECK(ranges.stage[stage].buffer_offset == next);
            next += counts[stage].buffer;
            CHECK(ranges.stage[stage].texture_offset == next);
            next += counts[stage].texture;
        }
        CHECK(next == sum);
    }
}

TEST_CASE("draw split ranges: Tiles refuses a gap, an overlap, a wrong count and a wrong total", "[draw-split]") {
    const Counts counts{{{2, 2}, {1, 0}, {0, 3}, {0, 0}, {1, 1}}};
    const auto good = D::ComputeRanges(counts);
    REQUIRE(D::Tiles(good, counts));
    {
        auto bad = good;
        bad.stage[1].buffer_offset += 1; // a gap
        CHECK_FALSE(D::Tiles(bad, counts));
    }
    {
        auto bad = good;
        bad.stage[2].texture_offset -= 1; // an overlap
        CHECK_FALSE(D::Tiles(bad, counts));
    }
    {
        auto bad = good;
        bad.stage[0].texture_count += 1; // a range longer than the stage has entries
        CHECK_FALSE(D::Tiles(bad, counts));
    }
    {
        auto bad = good;
        bad.total += 1;
        CHECK_FALSE(D::Tiles(bad, counts));
    }
    {
        auto bad = good;
        bad.total -= 1;
        CHECK_FALSE(D::Tiles(bad, counts));
    }
    {
        // The counts the pipeline has against ranges made from other counts.
        auto other = counts;
        other[4].buffer += 1;
        CHECK_FALSE(D::Tiles(good, other));
    }
}

TEST_CASE("draw split ranges: the verdict of a range", "[draw-split]") {
    CHECK(D::JudgeRange(4, 4) == D::RangeVerdict::Exact);
    CHECK(D::JudgeRange(0, 0) == D::RangeVerdict::Exact);
    CHECK(D::JudgeRange(4, 3) == D::RangeVerdict::Short);
    CHECK(D::JudgeRange(4, 0) == D::RangeVerdict::Short);
    CHECK(D::JudgeRange(4, 5) == D::RangeVerdict::Long);
    CHECK(D::JudgeRange(0, 1) == D::RangeVerdict::Long);
}

TEST_CASE("draw split overlay: the last write to a flag wins and a side sees its own pending changes", "[draw-split]") {
    D::DirtyOverlay overlay;
    CHECK(overlay.Empty());
    // Untouched flags read from the flags themselves.
    CHECK(overlay.Read(3, true));
    CHECK_FALSE(overlay.Read(4, false));
    overlay.Write(3, false);
    CHECK_FALSE(overlay.Read(3, true)); // its own clear, whatever the flag holds
    overlay.Write(3, true);
    CHECK(overlay.Read(3, false)); // set after clear
    overlay.Write(3, false);
    CHECK_FALSE(overlay.Read(3, true)); // clear after set
    overlay.Write(200, true); // a flag in the last word
    CHECK(overlay.Read(200, false));
    CHECK_FALSE(overlay.Empty());
    Flags flags;
    flags[3] = true;
    flags[5] = true;
    overlay.ApplyTo(flags);
    CHECK_FALSE(flags[3]);
    CHECK(flags[5]); // not touched
    CHECK(flags[200]);
    CHECK(flags.count() == 2);
    overlay.Reset();
    CHECK(overlay.Empty());
    CHECK(overlay.Read(3, true)); // the pending change is gone
    // A single change in the last word counts too.
    D::DirtyOverlay far;
    far.Write(255, false);
    CHECK_FALSE(far.Empty());
}

TEST_CASE("draw split overlay: applying the overlay gives what the writes in program order give", "[draw-split]") {
    std::mt19937 random{11};
    for (int round = 0; round < 300; ++round) {
        Flags real;
        for (std::size_t i = 0; i < 64; ++i) {
            real[i] = (random() & 1) != 0;
        }
        Flags expected = real;
        D::DirtyOverlay overlay;
        const int writes = 1 + static_cast<int>(random() % 40);
        for (int w = 0; w < writes; ++w) {
            const std::size_t index = random() % 64;
            const bool value = (random() & 1) != 0;
            overlay.Write(index, value);
            expected[index] = value;
            // A read in between sees the program order result.
            const std::size_t probe = random() % 64;
            CHECK(overlay.Read(probe, real[probe]) == expected[probe]);
        }
        overlay.ApplyTo(real);
        CHECK(real == expected);
    }
}

TEST_CASE("draw split overlay: conflicts are flags written by both sides or written by one and read by the other", "[draw-split]") {
    {
        D::DirtyOverlay texture;
        D::DirtyOverlay buffer;
        texture.Write(2, false); // render targets
        (void)texture.Read(2, true);
        buffer.Write(16, true); // vertex buffers
        (void)buffer.Read(16, false);
        CHECK(D::Conflicts(texture, buffer) == 0);
        CHECK(D::Conflicts(buffer, texture) == 0);
    }
    {
        D::DirtyOverlay a;
        D::DirtyOverlay b;
        a.Write(7, true);
        b.Write(7, false);
        CHECK(D::Conflicts(a, b) == 1); // written by both
    }
    {
        D::DirtyOverlay a;
        D::DirtyOverlay b;
        a.Write(9, true);
        (void)b.Read(9, false); // the real flag: b did not see a's write
        CHECK(D::Conflicts(a, b) == 1);
        CHECK(D::Conflicts(b, a) == 1);
    }
    {
        D::DirtyOverlay a;
        D::DirtyOverlay b;
        b.Write(9, true);
        (void)b.Read(9, false); // its own pending change: not a read of the flag
        a.Write(10, true);
        (void)a.Read(10, false);
        CHECK(D::Conflicts(a, b) == 0);
    }
    {
        D::DirtyOverlay a;
        D::DirtyOverlay b;
        a.Write(70, true);
        a.Write(130, true);
        b.Write(70, true);
        (void)b.Read(130, false);
        CHECK(D::Conflicts(a, b) == 2); // flags in other words are counted too
    }
}

TEST_CASE("draw split overlay: WriteFlag and ReadFlag go to the flags with no overlay and to the overlay with one", "[draw-split]") {
    REQUIRE(D::current_overlay == nullptr);
    Flags flags;
    D::WriteFlag(flags, 4, true, S::Site::DirtyRenderTargets);
    CHECK(flags[4]);
    CHECK(D::ReadFlag(flags, 4));
    D::DirtyOverlay overlay;
    {
        D::OverlayScope scope{overlay, flags};
        CHECK(D::current_overlay == &overlay);
        D::WriteFlag(flags, 4, false, S::Site::DirtyRenderTargets);
        D::WriteFlag(flags, 5, true, S::Site::DirtyRenderTargets);
        CHECK(flags[4]);                   // the flags are not touched during the side
        CHECK_FALSE(flags[5]);
        CHECK_FALSE(D::ReadFlag(flags, 4)); // the side sees its own change
        CHECK(D::ReadFlag(flags, 5));
    }
    CHECK(D::current_overlay == nullptr); // a normal end leaves the changes for the join
    CHECK(flags[4]);
    CHECK_FALSE(flags[5]);
    overlay.ApplyTo(flags);
    CHECK_FALSE(flags[4]);
    CHECK(flags[5]);
}

TEST_CASE("draw split overlay: a side that ends by an exception applies what it had pending", "[draw-split]") {
    Flags flags;
    flags[4] = true;
    D::DirtyOverlay overlay;
    try {
        D::OverlayScope scope{overlay, flags};
        D::WriteFlag(flags, 4, false, S::Site::DirtyRenderTargets);
        D::WriteFlag(flags, 6, true, S::Site::DirtyImageDeleted);
        throw std::runtime_error("a side failed");
    } catch (const std::runtime_error&) {
    }
    CHECK(D::current_overlay == nullptr);
    CHECK_FALSE(flags[4]); // the legacy order had made both writes before the exception
    CHECK(flags[6]);
    CHECK(overlay.Empty());
}

TEST_CASE("draw split overlay: CurrentOverlay leaves the flags alone, an exception included, and restores the previous overlay", "[draw-split]") {
    // docs/draw-path-plan.md 26: under draw_sides=parallel a side never applies its flags itself; the join does.
    Flags flags;
    flags[4] = true;
    D::DirtyOverlay outer;
    D::DirtyOverlay overlay;
    {
        D::OverlayScope a{outer, flags};
        try {
            D::CurrentOverlay scope{overlay};
            CHECK(D::current_overlay == &overlay);
            D::WriteFlag(flags, 4, false, S::Site::DirtyRenderTargets);
            D::WriteFlag(flags, 6, true, S::Site::DirtyImageDeleted);
            CHECK_FALSE(D::ReadFlag(flags, 4));
            throw std::runtime_error("a side failed");
        } catch (const std::runtime_error&) {
        }
        CHECK(D::current_overlay == &outer);
    }
    CHECK(D::current_overlay == nullptr);
    CHECK(flags[4]); // untouched: the pending changes stay in the overlay
    CHECK_FALSE(flags[6]);
    CHECK_FALSE(overlay.Empty());
    overlay.ApplyTo(flags);
    CHECK_FALSE(flags[4]);
    CHECK(flags[6]);
}

TEST_CASE("draw split overlay: scopes nest and restore the previous overlay", "[draw-split]") {
    Flags flags;
    D::DirtyOverlay outer;
    D::DirtyOverlay inner;
    {
        D::OverlayScope a{outer, flags};
        {
            D::OverlayScope b{inner, flags};
            CHECK(D::current_overlay == &inner);
        }
        CHECK(D::current_overlay == &outer);
    }
    CHECK(D::current_overlay == nullptr);
}

TEST_CASE("draw split overlay: a flag write inside a side is a crossing for the sides tracker only when it is direct", "[draw-split]") {
    // The PD-0 line: a write to the flags made while a side is current is a crossing (shared state write); a write the
    // overlay holds is not, which is what lets the line report the split order as divisible.
    Flags flags;
    (void)S::tracker.Take();
    S::tracker.BeginDraw(S::Path::Graphics, 100);
    S::tracker.Switch(S::Side::Texture, 110);
    D::DirtyOverlay overlay;
    {
        D::OverlayScope scope{overlay, flags};
        D::WriteFlag(flags, 2, false, S::Site::DirtyRenderTargets);
    }
    S::tracker.Switch(S::Side::None, 120);
    S::tracker.EndDraw(130);
    auto window = S::tracker.Take();
    CHECK(window.path[0].draws == 1);
    CHECK(window.path[0].splittable == 1);

    S::tracker.BeginDraw(S::Path::Graphics, 200);
    S::tracker.Switch(S::Side::Texture, 210);
    D::WriteFlag(flags, 2, false, S::Site::DirtyRenderTargets);
    S::tracker.Switch(S::Side::None, 220);
    S::tracker.EndDraw(230);
    window = S::tracker.Take();
    CHECK(window.path[0].draws == 1);
    CHECK(window.path[0].splittable == 0);
}

TEST_CASE("draw split overlay: another thread never sees the overlay of the thread that prepares the draw", "[draw-split]") {
    Flags flags;
    D::DirtyOverlay overlay;
    D::OverlayScope scope{overlay, flags};
    REQUIRE(D::current_overlay == &overlay);
    bool other_saw_none = false;
    Flags other_flags;
    std::thread other{[&] {
        other_saw_none = D::current_overlay == nullptr;
        // A write from another thread is made to the flags, as before.
        D::WriteFlag(other_flags, 9, true, S::Site::DirtyBufferDeleted);
    }};
    other.join();
    CHECK(other_saw_none);
    CHECK(other_flags[9]);
    CHECK(overlay.Empty());
}

TEST_CASE("draw split overlay: a set made in the flags at once during a side outlives the side's earlier pending clear", "[draw-split]") {
    // The scheduler's command buffer invalidation sets the vertex buffer flags (in the flags themselves) when a submission
    // happens inside the buffer side. Legacy order: the side cleared the flag, then the submission set it: the flag ends set.
    constexpr std::size_t vertex_buffers = 15;
    constexpr std::size_t vertex_buffer0 = 16;
    constexpr std::size_t index_buffer = 48;
    Flags real;
    D::DirtyOverlay buffer;
    buffer.Write(vertex_buffer0, false);
    buffer.Write(index_buffer, false);
    buffer.Write(100, false); // a flag of the invalidation set in another word of the mask
    Flags invalidation;
    invalidation[vertex_buffers] = true;
    invalidation[vertex_buffer0] = true;
    invalidation[100] = true;
    real |= invalidation; // what the submission does to the flags at once
    buffer.NoteSets(invalidation);
    CHECK(buffer.Read(vertex_buffer0, true));     // the side sees the set
    CHECK_FALSE(buffer.Read(index_buffer, true)); // its other pending clear stands
    buffer.ApplyTo(real);
    CHECK(real[vertex_buffers]);
    CHECK(real[vertex_buffer0]); // not cleared by the join
    CHECK(real[100]);
    CHECK_FALSE(real[index_buffer]);

    // A set that no side saw as a write is not a crossing: both sides may note the same flags, and a read of one by the
    // other is not a conflict.
    D::DirtyOverlay texture;
    texture.NoteSets(invalidation);
    D::DirtyOverlay other;
    other.NoteSets(invalidation);
    (void)other.Read(vertex_buffer0, true); // its own pending set: not a read of the flags
    CHECK(D::Conflicts(texture, other) == 0);
    D::DirtyOverlay reader;
    (void)reader.Read(vertex_buffer0, true); // a read of the flags themselves
    CHECK(D::Conflicts(texture, reader) == 0);
    CHECK(texture.Empty()); // nothing was written by the side

    // Without the NoteSets the join would clear a flag the submission set after the side's clear.
    D::DirtyOverlay without;
    without.Write(vertex_buffer0, false);
    Flags flags;
    flags[vertex_buffer0] = true; // set by the submission
    without.ApplyTo(flags);
    CHECK_FALSE(flags[vertex_buffer0]);
}

TEST_CASE("draw split late sets: outside a parallel draw a tracker set goes to the flags at once and to the current side",
          "[draw-split]") {
    Flags real;
    Flags mask;
    mask[15] = true;
    mask[100] = true;
    REQUIRE(D::current_late_sets == nullptr);
    D::TrackerSets(real, mask);
    CHECK(real[15]);
    CHECK(real[100]);
    Flags one;
    D::TrackerSet(one, 7);
    CHECK(one[7]);
    // Inside a split side the set is made at once and noted by the side, which then reads it even after its own clear.
    D::DirtyOverlay side;
    Flags flags;
    {
        const D::CurrentOverlay current{side};
        side.Write(16, false);
        D::TrackerSet(flags, 16);
        CHECK(D::ReadFlag(flags, 16));
    }
    CHECK(flags[16]);
}

TEST_CASE("draw split late sets: a submission the helper asked for, served after the buffer side, wins at the join",
          "[draw-split]") {
    // docs/draw-path-plan.md 26: the buffer side binds the vertex buffers and clears their flag; then the texture side asks
    // for a submission, which the back serves after the buffer side. The new command buffer has no vertex buffers bound,
    // so the flag must end set. Under split (texture side first) the submission came before the clear and the clear was
    // right; under parallel it comes after, in time, of every pending change of both sides.
    constexpr std::size_t vertex_buffer0 = 16;
    constexpr std::size_t render_targets = 1;
    Flags real; // the vertex buffers were bound by an earlier draw: their flag is clear
    real[render_targets] = true;
    D::DirtyOverlay texture;
    D::DirtyOverlay buffer;
    D::LateSets late;
    Flags invalidation;
    invalidation[vertex_buffer0] = true;
    {
        const D::LateSetsScope scope{late};
        {
            const D::CurrentOverlay current{buffer}; // the buffer side, on the back
            D::WriteFlag(real, vertex_buffer0, false, S::Site::DirtyRenderTargets);
        }
        {
            const D::CurrentOverlay current{texture}; // a request of the texture side, served on the back
            D::WriteFlag(real, render_targets, false, S::Site::DirtyRenderTargets);
            D::TrackerSets(real, invalidation);
            CHECK(D::ReadFlag(real, vertex_buffer0)); // the texture side reads the set
        }
        // The flag words were not written while the helper could read them.
        CHECK_FALSE(real[vertex_buffer0]);
        CHECK(real[render_targets]);
    }
    CHECK(D::current_late_sets == nullptr);
    D::ApplyParallelJoin(real, texture, buffer, late);
    CHECK(real[vertex_buffer0]);       // the late set wins over the buffer side's earlier clear
    CHECK_FALSE(real[render_targets]); // the texture side's own clear stands
}

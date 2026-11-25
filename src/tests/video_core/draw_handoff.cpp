// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.193 (draw_handoff): the lean comparison of the constant buffer bindings against the walk, the
// notes, the verify comparisons, the counters and the line.

#include <array>
#include <cstdint>
#include <random>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/draw_handoff.h"
#include "video_core/render_view.h"

namespace {
namespace H = VideoCommon::DrawHandoff;

// The shapes of Maxwell3D::State::ShaderStageInfo and ConstBufferInfo (5 stages of 32 banks).
struct Info {
    std::uint64_t address;
    std::uint32_t size;
    bool enabled;
};
struct Stage {
    std::array<Info, 32> const_buffers;
};
using Stages = std::array<Stage, 5>;
using Notes = H::BindNotes<5, 32>;
struct Change {
    std::uint8_t stage;
    std::uint8_t index;
    Info info;
};

struct Collect {
    std::vector<Change>& out;
    void operator()(std::uint8_t stage, std::uint8_t slot, const Info& info) const {
        out.push_back({stage, slot, info});
    }
};

// The engine side: a bind writes the binding and, noting, notes it (Maxwell3D::ProcessCBBind).
void Bind(Stages& engine, Notes& notes, std::size_t stage, std::size_t slot, Info info) {
    notes.Note(stage, slot);
    engine[stage].const_buffers[slot] = info;
}

} // namespace

TEST_CASE("draw_handoff: notes visit the bound bindings in the walk's order, once each", "[draw-handoff]") {
    Notes notes;
    CHECK(notes.Count() == 0);
    notes.Note(4, 31); // bit 159: the third word's last used
    notes.Note(0, 3);
    notes.Note(2, 0);  // bit 64: the second word
    notes.Note(0, 3);  // twice: once
    notes.Note(1, 31); // bit 63: the first word's last
    notes.Note(4, 0);  // bit 128: the third word
    std::vector<std::pair<int, int>> seen;
    notes.ForEach([&](std::uint8_t stage, std::uint8_t slot) { seen.emplace_back(stage, slot); });
    CHECK(seen == std::vector<std::pair<int, int>>{{0, 3}, {1, 31}, {2, 0}, {4, 0}, {4, 31}});
    CHECK(notes.Count() == 5);
    CHECK_FALSE(notes.Outside());
    notes.Clear();
    CHECK(notes.Count() == 0);
}

TEST_CASE("draw_handoff: a bind outside the table is not dropped, it asks for the walk", "[draw-handoff]") {
    Notes notes;
    notes.Note(5, 0);
    CHECK(notes.Outside());
    CHECK(notes.Count() == 0);
    notes.Clear();
    CHECK_FALSE(notes.Outside());
    notes.Note(0, 32);
    CHECK(notes.Outside());
    notes.Clear();
    notes.Note(4, 31);
    CHECK_FALSE(notes.Outside());
}

TEST_CASE("draw_handoff: lean finds the walk's changes, in its order, over random binds", "[draw-handoff]") {
    std::mt19937 random{11};
    Stages engine{};
    Stages sent_walk{};
    Stages sent_lean{};
    Notes notes;
    for (int packet = 0; packet < 400; ++packet) {
        const int binds = static_cast<int>(random() % 6);
        for (int i = 0; i < binds; ++i) {
            const std::size_t stage = random() % 5;
            const std::size_t slot = random() % 32;
            // A rebind to the same value is noted and sent by neither way.
            Info info = engine[stage].const_buffers[slot];
            switch (random() % 4) {
            case 0:
                info.address = (random() % 8) * 0x100;
                break;
            case 1:
                info.size = static_cast<std::uint32_t>(random() % 3) * 0x100;
                break;
            case 2:
                info.enabled = !info.enabled;
                break;
            default:
                break;
            }
            Bind(engine, notes, stage, slot, info);
        }
        std::vector<Change> walk, lean;
        const std::uint32_t walked = H::WalkChanges(engine, sent_walk, Collect{walk});
        const std::uint32_t leaned = H::NotedChanges(engine, sent_lean, notes, Collect{lean});
        notes.Clear();
        INFO("packet " << packet);
        REQUIRE(walked == walk.size());
        REQUIRE(leaned == lean.size());
        CHECK(H::SameChanges(walk.data(), walked, lean.data(), leaned));
        CHECK(H::SameBindings(sent_walk, sent_lean));
        CHECK(H::SameBindings(sent_lean, engine));
    }
}

TEST_CASE("draw_handoff: lean compares only what was noted", "[draw-handoff]") {
    Stages engine{};
    Stages sent{};
    Notes notes;
    // A binding changed without a note (what the notes must never miss) is not seen: the notes are the contract.
    engine[2].const_buffers[4].address = 0x1000;
    std::vector<Change> out;
    CHECK(H::NotedChanges(engine, sent, notes, Collect{out}) == 0);
    CHECK(out.empty());
    notes.Note(2, 4);
    CHECK(H::NotedChanges(engine, sent, notes, Collect{out}) == 1);
    REQUIRE(out.size() == 1);
    CHECK(out[0].stage == 2);
    CHECK(out[0].index == 4);
    CHECK(out[0].info.address == 0x1000);
    CHECK(sent[2].const_buffers[4].address == 0x1000);
    // Noted again with nothing new: compared, not sent.
    out.clear();
    CHECK(H::NotedChanges(engine, sent, notes, Collect{out}) == 0);
}

TEST_CASE("draw_handoff: each field of a binding counts as a change", "[draw-handoff]") {
    const Info base{0x100, 0x40, true};
    CHECK_FALSE(H::BindingDiffers(base, base));
    CHECK(H::BindingDiffers(Info{0x200, 0x40, true}, base));
    CHECK(H::BindingDiffers(Info{0x100, 0x80, true}, base));
    CHECK(H::BindingDiffers(Info{0x100, 0x40, false}, base));
}

TEST_CASE("draw_handoff: verify tells change lists and bindings apart", "[draw-handoff]") {
    const std::array<Change, 2> a{{{0, 1, {0x100, 0x40, true}}, {3, 2, {0x200, 0x40, true}}}};
    std::array<Change, 2> b = a;
    CHECK(H::SameChanges(a.data(), 2, b.data(), 2));
    CHECK_FALSE(H::SameChanges(a.data(), 2, b.data(), 1));
    b[1].stage = 4;
    CHECK_FALSE(H::SameChanges(a.data(), 2, b.data(), 2));
    b = a;
    b[0].index = 2;
    CHECK_FALSE(H::SameChanges(a.data(), 2, b.data(), 2));
    b = a;
    b[1].info.size = 0x80;
    CHECK_FALSE(H::SameChanges(a.data(), 2, b.data(), 2));
    Stages x{};
    Stages y{};
    CHECK(H::SameBindings(x, y));
    y[4].const_buffers[31].enabled = true;
    CHECK_FALSE(H::SameBindings(x, y));
}

TEST_CASE("draw_handoff: verify compares two handle captures as R reads them", "[draw-handoff]") {
    namespace RV = VideoCommon::RenderView;
    struct Shape {
        std::uint32_t word = 1;
        std::uint8_t byte = 0xab;
        std::uint64_t base = 0x5000;
        std::uint64_t past_bound = 0;
        std::uint32_t tic = 3;
        bool block_first = false; ///< one block more, ahead of the others (the arena offsets move too)
        bool block_last = false;  ///< one block more, after the others
        bool record_last = false; ///< one record more, after the others
    };
    const auto fill = [](RV::HandleCapture& capture, const Shape& shape) {
        capture.Clear();
        if (shape.block_first) {
            (void)capture.AllocateBlockBytes(capture.AddBlock(9), 8);
        }
        capture.Add(0x1000, shape.word);
        capture.Add(0x0800, 7);
        RV::BlockCapture& block = capture.AddBlock(1);
        block.base = shape.base;
        block.past_bound_bytes = shape.past_bound;
        for (auto& b : capture.AllocateBlockBytes(block, 4)) {
            b = shape.byte;
        }
        if (shape.block_last) {
            (void)capture.AllocateBlockBytes(capture.AddBlock(9), 8);
        }
        capture.AddRecord(2).tic = shape.tic;
        if (shape.record_last) {
            capture.AddRecord(5);
        }
        capture.Seal();
    };
    RV::HandleCapture a, b;
    fill(a, {});
    fill(b, {});
    CHECK(a.SameAs(b));
    const auto differs = [&](const Shape& shape) {
        fill(b, shape);
        return !a.SameAs(b);
    };
    CHECK(differs({.word = 2}));
    CHECK(differs({.byte = 0xac}));
    CHECK(differs({.base = 0x6000}));
    CHECK(differs({.past_bound = 4}));
    CHECK(differs({.tic = 4}));
    CHECK(differs({.block_first = true}));
    CHECK(differs({.block_last = true}));
    CHECK(differs({.record_last = true}));
    // Two empty (refused) captures are the same.
    a.Clear();
    b.Clear();
    CHECK(a.SameAs(b));
    // The same word, sealed on one side only: R finds nothing in the unsealed one.
    a.Add(0x10, 1);
    a.Seal();
    b.Add(0x10, 1);
    CHECK_FALSE(a.SameAs(b));
    b.Seal();
    CHECK(a.SameAs(b));
}

TEST_CASE("draw_handoff: verify counts every difference and asks to log the first ones", "[draw-handoff]") {
    H::Counters c;
    for (std::uint64_t i = 0; i < H::kLoggedDifferences; ++i) {
        CHECK(H::CountMismatch(c));
    }
    CHECK_FALSE(H::CountMismatch(c));
    const H::Totals t = H::Take(c);
    CHECK(t.verify_mismatches == H::kLoggedDifferences + 1);
    CHECK(t.verify_mismatches_total == H::kLoggedDifferences + 1);
    // The window is taken, the process total is not.
    const H::Totals next = H::Take(c);
    CHECK(next.verify_mismatches == 0);
    CHECK(next.verify_mismatches_total == H::kLoggedDifferences + 1);
}

TEST_CASE("draw_handoff: the line", "[draw-handoff]") {
    H::Counters c;
    c.draws = 200;
    c.updates = 400;
    c.bindings_looked = 1000;
    c.view_bytes = 80000;
    c.capture_stages_skipped = 600;
    c.fallbacks[0] = 4;
    c.fallbacks[1] = 2;
    c.fallbacks[2] = 6;
    c.fallbacks[3] = 8;
    c.verify_compared = 400;
    c.verify_mismatches = 6;
    c.verify_capture_mismatches = 4;
    const std::string line = H::Line(H::Mode::Lean, H::Take(c), 2.0);
    CHECK(line ==
          "Draw hand-off (draw_handoff=lean, draw-path-plan 32.193): draws 100/s, view updates 200/s; per update: "
          "bindings compared 2.5 (the walk compares 160), view state carried 200.0 B; capture stages skipped 3.0 per "
          "draw; walked instead: stages whole 2/s, bound engine changed 1/s, not noted yet 3/s, bind outside the table "
          "4/s; verify: packets compared 200/s, different 3/s (must be 0; in the handle capture 2/s), 0 so far");
    CHECK(H::Line(H::Mode::Verify, H::Take(c), 0.0).starts_with("Draw hand-off (draw_handoff=verify, "));
    CHECK(H::Line(H::Mode::VerifySelf, H::Take(c), 1.0).find("in the handle capture 0/s") != std::string::npos);
    CHECK(std::string{H::ModeName(H::Mode::Walk)} == "walk");
    // docs/draw-path-plan.md 32.207: the control mode and which modes keep the bind notes.
    CHECK(std::string{H::ModeName(H::Mode::VerifySelf)} == "verify-self");
    CHECK(std::string{H::ModeName(H::Mode::Verify)} == "verify");
    CHECK(std::string{H::ModeName(H::Mode::Lean)} == "lean");
    CHECK(H::UsesNotes(H::Mode::Lean));
    CHECK(H::UsesNotes(H::Mode::Verify));
    CHECK_FALSE(H::UsesNotes(H::Mode::VerifySelf));
    CHECK_FALSE(H::UsesNotes(H::Mode::Walk));
}

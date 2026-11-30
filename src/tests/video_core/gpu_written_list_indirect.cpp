// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <cstdint>
#include <span>
#include <utility>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "video_core/gpu_written_list_indirect.h"

namespace {

namespace LI = VideoCommon::ListIndirect;

LI::EntryShape Call(LI::Engine engine, std::uint32_t size, std::uint32_t method = 0xe74) {
    LI::EntryShape shape;
    shape.size = size;
    shape.method = method;
    shape.method_count = size;
    shape.engine = engine;
    return shape;
}

} // Anonymous namespace

TEST_CASE("ListIndirect: a compute macro call of 1 to 3 parameters is the compute kind", "[gpu-written-list-indirect]") {
    for (std::uint32_t size = 1; size <= LI::MaxCallWords; ++size) {
        INFO(size);
        const LI::Classified classified = LI::Classify(Call(LI::Engine::Compute, size));
        CHECK(classified.candidate);
        CHECK(classified.kind == LI::Kind::ComputeCall);
    }
    // Four words: more than a grid, read as cut.
    const LI::Classified four = LI::Classify(Call(LI::Engine::Compute, 4));
    CHECK_FALSE(four.candidate);
    CHECK(four.reason == LI::FallBack::OtherEngine);
}

TEST_CASE("ListIndirect: a 3D macro call of 2 parameters is the draw kind, of another size none",
          "[gpu-written-list-indirect]") {
    const LI::Classified draw = LI::Classify(Call(LI::Engine::Maxwell3D, 2, 0xe62));
    CHECK(draw.candidate);
    CHECK(draw.kind == LI::Kind::DrawCall);
    for (const std::uint32_t size : {1U, 3U, 5U}) {
        INFO(size);
        const LI::Classified other = LI::Classify(Call(LI::Engine::Maxwell3D, size, 0xe62));
        CHECK_FALSE(other.candidate);
        CHECK(other.reason == LI::FallBack::OtherEngine);
    }
    for (const LI::Engine engine : {LI::Engine::Other, LI::Engine::None}) {
        const LI::Classified other = LI::Classify(Call(engine, 2));
        CHECK_FALSE(other.candidate);
        CHECK(other.reason == LI::FallBack::OtherEngine);
    }
}

TEST_CASE("ListIndirect: an entry that is not all the parameters of one call, from its first, is none",
          "[gpu-written-list-indirect]") {
    // Commands (no method header continued).
    LI::EntryShape commands = Call(LI::Engine::Compute, 3);
    commands.method_count = 0;
    CHECK(LI::Classify(commands).reason == LI::FallBack::NotCall);
    // More words than the call takes, or fewer (the call goes on in the next entry).
    LI::EntryShape longer = Call(LI::Engine::Compute, 3);
    longer.method_count = 2;
    CHECK(LI::Classify(longer).reason == LI::FallBack::NotCall);
    LI::EntryShape shorter = Call(LI::Engine::Compute, 2);
    shorter.method_count = 3;
    CHECK(LI::Classify(shorter).reason == LI::FallBack::NotCall);
    // The data of a method below the macros.
    CHECK(LI::Classify(Call(LI::Engine::Compute, 3, 0x6d)).reason == LI::FallBack::NotCall);
    CHECK(LI::Classify(Call(LI::Engine::Compute, 3, 0xdfe)).reason == LI::FallBack::NotCall);
    // The odd method: the call took its first parameter before this entry.
    CHECK(LI::Classify(Call(LI::Engine::Compute, 2, 0xe75)).reason == LI::FallBack::NotCall);
    // Empty.
    CHECK(LI::Classify(Call(LI::Engine::Compute, 0)).reason == LI::FallBack::NotCall);
    // The first macro method is a call.
    CHECK(LI::Classify(Call(LI::Engine::Compute, 1, LI::MacroRegistersStart)).candidate);
}

TEST_CASE("ListIndirect: a resumed entry falls back before anything else", "[gpu-written-list-indirect]") {
    LI::EntryShape resumed = Call(LI::Engine::Compute, 3);
    resumed.resumed = true;
    const LI::Classified classified = LI::Classify(resumed);
    CHECK_FALSE(classified.candidate);
    CHECK(classified.reason == LI::FallBack::Resumed);
    resumed.method_count = 0;
    CHECK(LI::Classify(resumed).reason == LI::FallBack::Resumed);
}

TEST_CASE("ListIndirect: every reason and kind has a name for the report line", "[gpu-written-list-indirect]") {
    for (const auto names : {std::span<const std::string_view>{LI::kind_names},
                             std::span<const std::string_view>{LI::fall_back_names},
                             std::span<const std::string_view>{LI::read_back_names},
                             std::span<const std::string_view>{LI::draw_read_back_names}}) {
        for (const std::string_view name : names) {
            CHECK_FALSE(name.empty());
        }
    }
}

namespace {

/// A draw whose parameters are slot 5's words as its command was built from them (count word 0, first word 1).
LI::DrawFacts CarriedDraw() {
    LI::DrawFacts facts;
    facts.count = LI::Placeholder(5, 0);
    facts.first = LI::Placeholder(5, 1);
    facts.instances = 1;
    facts.held = true;
    facts.command = LI::DrawWords{0, 1};
    return facts;
}

} // Anonymous namespace

TEST_CASE("ListIndirect draw: a draw's parameters name a slot when either is a placeholder",
          "[gpu-written-list-indirect]") {
    CHECK(LI::DrawSlot(LI::Placeholder(5, 0), LI::Placeholder(5, 1)) == 5U);
    CHECK(LI::DrawSlot(12, LI::Placeholder(7, 1)) == 7U);
    CHECK(LI::DrawSlot(LI::Placeholder(9, 1), 0) == 9U);
    CHECK_FALSE(LI::DrawSlot(12, 0));
    CHECK_FALSE(LI::DrawSlot(LI::PlaceholderMagic | 3, 0)); // The magic with no word: the guest's own count
}

TEST_CASE("ListIndirect draw: the back draws from the slot's command only for the words it was built from, once",
          "[gpu-written-list-indirect]") {
    CHECK_FALSE(LI::CheckDraw(5, CarriedDraw()));
    // The command was built the other way round, or not at all, or the parameters are of another slot or a constant.
    LI::DrawFacts swapped = CarriedDraw();
    swapped.command = LI::DrawWords{1, 0};
    CHECK(LI::CheckDraw(5, swapped) == LI::DrawReadBack::Mixed);
    LI::DrawFacts none = CarriedDraw();
    none.command.reset();
    CHECK(LI::CheckDraw(5, none) == LI::DrawReadBack::Mixed);
    LI::DrawFacts constant = CarriedDraw();
    constant.first = 0;
    CHECK(LI::CheckDraw(5, constant) == LI::DrawReadBack::Mixed);
    LI::DrawFacts other = CarriedDraw();
    other.first = LI::Placeholder(6, 1);
    CHECK(LI::CheckDraw(5, other) == LI::DrawReadBack::Mixed);
    // The command draws one instance from instance 0.
    for (const auto& [instances, base] : {std::pair{2U, 0U}, std::pair{1U, 3U}, std::pair{0U, 0U}}) {
        LI::DrawFacts instanced = CarriedDraw();
        instanced.instances = instances;
        instanced.base_instance = base;
        CHECK(LI::CheckDraw(5, instanced) == LI::DrawReadBack::Instanced);
    }
    LI::DrawFacts quads = CarriedDraw();
    quads.quads = true;
    CHECK(LI::CheckDraw(5, quads) == LI::DrawReadBack::Quads);
    LI::DrawFacts feedback = CarriedDraw();
    feedback.transform_feedback = true;
    CHECK(LI::CheckDraw(5, feedback) == LI::DrawReadBack::TransformFeedback);
    // A slot nothing holds comes first: its words may be another entry's.
    LI::DrawFacts loose = CarriedDraw();
    loose.held = false;
    loose.quads = true;
    CHECK(LI::CheckDraw(5, loose) == LI::DrawReadBack::NotHeld);
}

TEST_CASE("ListIndirect draw: a read back replaces each placeholder by its slot's word", "[gpu-written-list-indirect]") {
    int reads = 0;
    const auto read = [&reads](std::uint32_t slot) {
        ++reads;
        return std::array<std::uint32_t, LI::SlotWords>{slot * 10, slot * 10 + 1, slot * 10 + 2};
    };
    CHECK(LI::ResolveWord(LI::Placeholder(4, 1), read) == 41U);
    CHECK(LI::ResolveWord(LI::Placeholder(6, 0), read) == 60U);
    CHECK(LI::ResolveWord(77, read) == 77U);
    CHECK(reads == 2);
}

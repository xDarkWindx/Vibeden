// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdint>
#include <span>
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
                             std::span<const std::string_view>{LI::read_back_names}}) {
        for (const std::string_view name : names) {
            CHECK_FALSE(name.empty());
        }
    }
}

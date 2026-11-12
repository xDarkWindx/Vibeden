// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// B4 step 6 (docs/native-shader-gaps.md S15.37 S15-B4, S15.44): video_core/mesh_state.h, the copy of the mesh state
// the task and mesh programs are translated with. tools/mesh-state-harness builds this file alone.

#include <catch2/catch_test_macros.hpp>

#include "video_core/mesh_state.h"

namespace {
VideoCommon::MeshState Sample() {
    VideoCommon::MeshState state;
    state.control = 1;
    state.shader_a = 4U | (64U << 4) | (126U << 13);
    state.shader_b = 32U << 20;
    state.init = 8U | (2U << 12) | (1U << 22);
    state.has_header = true;
    for (std::uint32_t word = 0; word < VideoCommon::MeshState::HeaderWords; ++word) {
        state.header[word] = 0x01010101U * (word + 1);
    }
    return state;
}
} // Anonymous namespace

TEST_CASE("Mesh state hash changes with any one register, header word or the header's presence", "[mesh-state]") {
    const VideoCommon::MeshState base{Sample()};
    const std::uint64_t hash{base.Hash()};
    REQUIRE(hash != 0);
    REQUIRE(Sample().Hash() == hash);
    for (std::uint32_t VideoCommon::MeshState::*field : {&VideoCommon::MeshState::control,
                                                        &VideoCommon::MeshState::shader_a,
                                                        &VideoCommon::MeshState::shader_b,
                                                        &VideoCommon::MeshState::init}) {
        VideoCommon::MeshState changed{base};
        changed.*field ^= 0x10;
        REQUIRE(changed.Hash() != hash);
        REQUIRE_FALSE(changed == base);
    }
    for (std::size_t word = 0; word < VideoCommon::MeshState::HeaderWords; ++word) {
        VideoCommon::MeshState changed{base};
        changed.header[word] ^= 0x100;
        INFO("header word " << word);
        REQUIRE(changed.Hash() != hash);
    }
    VideoCommon::MeshState without{base};
    without.has_header = false;
    REQUIRE(without.Hash() != hash);
}

TEST_CASE("The same code is a different program as task and as mesh, and with another state", "[mesh-state]") {
    const VideoCommon::MeshState state{Sample()};
    constexpr std::uint64_t code = 0x123456789abcdef0ULL;
    REQUIRE(state.ProgramHash(code, true) != state.ProgramHash(code, false));
    REQUIRE(state.ProgramHash(code, true) == Sample().ProgramHash(code, true));
    VideoCommon::MeshState other{state};
    other.shader_a ^= 1;
    REQUIRE(other.ProgramHash(code, false) != state.ProgramHash(code, false));
    REQUIRE(state.ProgramHash(code, false) != code);
}

TEST_CASE("A kept mesh state does not follow its origin", "[mesh-state]") {
    VideoCommon::MeshState origin{Sample()};
    const VideoCommon::MeshState kept{origin};
    const std::uint64_t hash{kept.Hash()};
    origin.shader_a = 0;
    origin.header[3] = 0;
    REQUIRE(kept.shader_a == Sample().shader_a);
    REQUIRE(kept.header[3] == Sample().header[3]);
    REQUIRE(kept.Hash() == hash);
}

TEST_CASE("The header is refreshed when it changed in memory, and only then", "[mesh-state]") {
    const VideoCommon::MeshState last{Sample()};
    REQUIRE_FALSE(VideoCommon::NeedsRefresh(last, true, last.header));
    auto changed{last.header};
    changed[19] ^= 1;
    REQUIRE(VideoCommon::NeedsRefresh(last, true, changed));
    REQUIRE(VideoCommon::NeedsRefresh(last, false, {}));
    VideoCommon::MeshState none{last};
    none.has_header = false;
    none.header = {};
    REQUIRE(VideoCommon::NeedsRefresh(none, true, {}));
    REQUIRE_FALSE(VideoCommon::NeedsRefresh(none, false, {}));
}

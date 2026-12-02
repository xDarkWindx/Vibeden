// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.178 FN2-B1 item 1: the owner of each query streamer (video_core/query_cache/streamer_owner.h).

#include <catch2/catch_test_macros.hpp>

#include "video_core/query_cache/streamer_owner.h"

namespace {
using VideoCommon::QueryType;
namespace SO = VideoCommon::StreamerOwnership;
} // namespace

TEST_CASE("FN2 streamer owners: the guest streamer and its stub are the back's, the counters the render thread's",
          "[fence-post][fn2]") {
    // The types renderer_vulkan/vk_query_cache.cpp GetStreamerInterface maps to a streamer.
    CHECK(SO::OwnerOf(QueryType::Payload) == SO::Owner::Back);
    CHECK(SO::OwnerOf(QueryType::StreamingPrimitivesNeededMinusSucceeded) == SO::Owner::Back);
    CHECK(SO::OwnerOf(QueryType::ZPassPixelCount64) == SO::Owner::Render);
    CHECK(SO::OwnerOf(QueryType::StreamingByteCount) == SO::Owner::Render);
    CHECK(SO::OwnerOf(QueryType::StreamingPrimitivesNeeded) == SO::Owner::Render);
    CHECK(SO::OwnerOf(QueryType::VtgPrimitivesOut) == SO::Owner::Render);
    CHECK(SO::OwnerOf(QueryType::StreamingPrimitivesSucceeded) == SO::Owner::Render);
    // A type without a streamer is never visited; it answers the side that never commits on the render thread.
    CHECK(SO::OwnerOf(QueryType::ZCullStats0) == SO::Owner::Back);
}

TEST_CASE("FN2 streamer owners: the masks split by streamer id, and a streamer of both sides stays with the back, named",
          "[fence-post][fn2]") {
    SO::Masks masks;
    masks.Note(0, SO::Owner::Back);
    masks.Note(1, SO::Owner::Render);
    masks.Note(3, SO::Owner::Render);
    masks.Note(3, SO::Owner::Render); // three types of one streamer, as the primitives one
    CHECK(masks.back == 0b0001);
    CHECK(masks.render == 0b1010);
    CHECK(masks.conflicting == 0);
    // A streamer two types map to with different owners, in either order.
    masks.Note(1, SO::Owner::Back);
    masks.Note(5, SO::Owner::Back);
    masks.Note(5, SO::Owner::Render);
    CHECK(masks.conflicting == 0b100010);
    CHECK((masks.render & masks.conflicting) == 0);
    CHECK((masks.back & masks.conflicting) == masks.conflicting);
    CHECK(masks.render == 0b1000);
    // A later Render note of a conflicting streamer does not move it back to the render side.
    masks.Note(5, SO::Owner::Render);
    CHECK((masks.render & (std::uint64_t{1} << 5)) == 0);
}

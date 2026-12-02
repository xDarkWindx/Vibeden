// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>

#include "video_core/query_cache/types.h"

// docs/critical-path-study.md 10.178 FN2-B1 item 1 (the first commit of FN2): which thread owns each query streamer, so that a
// fence the render thread plays from a posted packet (posted_fence=post) commits only the streamers it owns and the back
// thread, at the post, requires its own to have nothing pending. "back": written by the back thread without catching the
// render thread up. "render": written only by the render thread, or by the back thread with the render thread stopped (after
// CatchUpRender, or a lent body with the back parked). The fence thread's pops (PopUnsyncedQueries, the report operations
// and UnregisterPending's list, pending_unregister) are the same for both and do not change with FN2.
// Evidence, by streamer (renderer_vulkan/vk_query_cache.cpp GetStreamerInterface maps the types to them):
//  - Payload, GuestStreamer: back. TryPayloadQueryOnEngine writes it on the back with the render thread running
//    (vk_rasterizer.cpp ReportAt from TryPayloadQueryOnEngine, payload_query_on_engine=on); TryPostWaitForIdle takes its
//    pending values there (wfi_guest_sync=carry, TakePendingSync). The render thread never writes it: PostsQuery posts only
//    samples reports (render_view.h), so no Payload report is played there.
//  - StreamingPrimitivesNeededMinusSucceeded, StubStreamer (a GuestStreamer): back, as the planner's text names it. Today it is
//    written only after a catch-up (Query reaches the render thread for every type but Payload); classing it with the back
//    is the conservative side: the back requires it empty at the post and the render thread never visits it there.
//  - ZPassPixelCount64, SamplesStreamer: render. PlayDraw, ClearOn and RunCarried write it on the render thread; the back
//    writes it only after CatchUpRender or in a lent body (PrepareDraw, ResetCounter, DrawTexture, DrainCarriedOnEngine).
//    unbudgeted_ledger_mutations is an atomic count, not state.
//  - StreamingByteCount, TFBCounterStreamer: render. Scheduler::EndRenderPass closes it on whichever thread records (the
//    render thread for a posted draw); HandleTransformFeedback runs in a lent body (LendReason::TransformFeedback), and its
//    reports and resets reach the render thread first.
//  - StreamingPrimitivesNeeded, VtgPrimitivesOut, StreamingPrimitivesSucceeded, PrimitivesSucceededStreamer: render. Its
//    reports and resets reach the render thread first; it depends on the TFB streamer (GetDependentMask), also render's.
namespace VideoCommon::StreamerOwnership {

enum class Owner : std::uint8_t { Back, Render };

/// The owner of the streamer a report type maps to. A type without a streamer (the runtime returns none) answers Back: it is
/// never visited, and Back is the side that never commits on the render thread.
[[nodiscard]] constexpr Owner OwnerOf(QueryType type) noexcept {
    switch (type) {
    case QueryType::ZPassPixelCount64:
    case QueryType::StreamingByteCount:
    case QueryType::StreamingPrimitivesNeeded:
    case QueryType::VtgPrimitivesOut:
    case QueryType::StreamingPrimitivesSucceeded:
        return Owner::Render;
    default:
        return Owner::Back;
    }
}

/// The streamers of each side, by streamer id (one bit each). A streamer that two types map to with different owners goes to
/// `conflicting` and to `back` (never committed by the render thread, required quiet by the back): the cache logs it.
struct Masks {
    std::uint64_t back{};
    std::uint64_t render{};
    std::uint64_t conflicting{};

    constexpr void Note(std::size_t streamer_id, Owner owner) noexcept {
        const std::uint64_t bit = std::uint64_t{1} << streamer_id;
        if (owner == Owner::Back) {
            back |= bit;
        } else {
            render |= bit;
        }
        if ((back & render & bit) != 0) {
            conflicting |= bit;
            render &= ~bit;
        }
    }
};

} // namespace VideoCommon::StreamerOwnership

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// The flow of the blkcmp capture (docs/list-diag-design.md, 3.8 and 12.3), taken out of BufferCache::BlkcmpCapture so that the harness
// can run THE flow, not a copy of it. It touches the world only through two parameters:
//
//   Diag, the protocol side (the production one wraps the session hooks of list_diag.h, a test one wraps a Protocol):
//     const Request* Pending(u64 addr, u64 size)         the pending request of this thread, if it is for this range
//     bool TakeToken()                                   pays for it (budget); false: discarded and counted
//     void Discard(BlkcmpReason)                         ends the request without a comparison
//     void Compare(const u8* old_bytes, offsets, payload, finish_us, staging_coherent)
//     static u64 Layout(const Request&, offsets)         offsets of the parts in the staging buffer; returns the size to ask for
//
//   Env, what the caller's cache and runtime do (BufferCache::BlkcmpEnv in the emulator, a scripted one in the tests):
//     static constexpr bool kUsesMemoryMaps
//     bool FindSingleBuffer(u64 addr, u64 size)          a pure query: ONE buffer holds the whole range (never FindBuffer, which can
//                                                        synchronize writes and create a buffer)
//     Staging DownloadStaging(u64 total)                 the diagnostic's own staging buffer (not DownloadBufferMemory, which writes
//                                                        the guest and moves the tracking)
//     void CopyParts(Staging&, const Request&, offsets)  the copies buffer -> staging, one per part
//     u64 Finish()                                       waits for the GPU; returns the microseconds it took
//     StagingState Coherence(const Staging&)             Coherent, NonCoherent or NotFound (no entry in the pool)
//     void Invalidate(const Staging&)                    makes the data the GPU wrote visible to the CPU
//     const u8* Mapped(const Staging&)                   the mapped bytes (only read when the entry was found)

#include <array>
#include <span>

#include "common/common_types.h"
#include "video_core/list_diag/counters.h"
#include "video_core/list_diag/protocol.h"

namespace VideoCommon::ListDiag {

enum class StagingAction : u8 { Cancel, Compare };

/// What to do after the Finish with what the pool says about the staging buffer (pure).
struct StagingDecision {
    StagingAction action = StagingAction::Cancel;
    bool invalidate = false; ///< make the data visible before reading it
    bool coherent = false;   ///< the value handed to the comparison
};

[[nodiscard]] constexpr StagingDecision DecideStaging(StagingState state) {
    switch (state) {
    case StagingState::Coherent:
        return {StagingAction::Compare, false, true};
    case StagingState::NonCoherent:
        return {StagingAction::Compare, true, false};
    case StagingState::NotFound:
        break;
    }
    // Without the pool entry nothing shows that the mapped span is valid: cancel, do not read the bytes.
    return {StagingAction::Cancel, false, false};
}

/// The capture, in the order the code had before the extraction: no memory maps, no single buffer, a stale request or no budget (already
/// counted, silent), the copies, the Finish, the coherence, the invalidation, the comparison.
template <class Diag, class Env>
void RunBlkcmp(Diag& diag, Env& env, u64 addr, u64 size, std::span<const u8> payload) {
    if constexpr (!Env::kUsesMemoryMaps) {
        diag.Discard(BlkcmpReason::NoMemoryMaps);
        return;
    } else {
        if (!env.FindSingleBuffer(addr, size)) {
            diag.Discard(BlkcmpReason::NoSingleBuffer);
            return;
        }
        const auto* const request = diag.Pending(addr, size);
        if (request == nullptr || !diag.TakeToken()) {
            return; // stale or without budget: already counted
        }
        std::array<u64, kBlkcmpParts> offsets{};
        const u64 total = Diag::Layout(*request, offsets);
        auto staging = env.DownloadStaging(total);
        env.CopyParts(staging, *request, offsets);
        const u64 finish_us = env.Finish();
        // The memory of the staging buffer is only host coherent if its type says so; when it is not, the data the GPU wrote is not
        // visible to the CPU until it is invalidated (docs/list-diag-design.md, 3.8.10; inventory 7.7).
        const StagingDecision decision = DecideStaging(env.Coherence(staging));
        if (decision.action == StagingAction::Cancel) {
            diag.Discard(BlkcmpReason::NoStaging);
            return;
        }
        if (decision.invalidate) {
            env.Invalidate(staging);
        }
        diag.Compare(env.Mapped(staging), offsets, payload, finish_us, decision.coherent);
    }
}

} // namespace VideoCommon::ListDiag

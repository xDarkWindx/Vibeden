// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>

#include "video_core/fence_wait_stats.h"

// docs/speed-round.md V1.2 and V9.1: when the front waits for the host GPU on a native semaphore acquire that is still
// unmet after its drain (policy native_acquire_fences, Core::Policy). The releases that satisfy those acquires come
// from command lists of another channel, not yet processed, or from the guest CPU, but the forced wait also delivers to
// the guest what the fence manager holds (buffer downloads, query batches, fence operations), which the guest may read
// without synchronising (V1.5). "force" (the default) waits at every unmet acquire, as before V1; "idle" (selectable,
// breaks the image: V1.5) keeps the forced wait only for when the channel is suspended and the front has nothing else
// from the guest to process, once per suspension; "quiet" (V9.1) skips it only when the fence manager has nothing to
// deliver (FenceWaitStats::IsQuiet), and forces it otherwise or when the backend does not say. "deliver" (32.177 of
// docs/draw-path-plan.md, an experiment) forces only when a buffer or image download destined to guest memory is
// pending (FenceWaitStats::DownloadPending), what V1.5 found the guest reads; fences in flight without one, fence
// operations and query flushes do not force. "deliver-queries" forces for query flushes too. Both keep idle's forced
// wait on the first idle turn of a suspension: an operation waiting for the next fence (a release, a sync point) gets
// it there, as with idle.
// Pure: the caller (Tegra::Engines::Puller) does what the action says.
namespace Tegra::Engines::NativeAcquireFences {

enum class Mode : std::uint8_t {
    Idle,  ///< Not the default (V1.5): no forced wait at the acquire; one per suspension on an idle turn.
    Force, ///< The default, as before V1: the forced wait at every unmet acquire, none while suspended.
    Quiet, ///< V9.1: the forced wait at an unmet acquire unless no fence work is pending; none while suspended.
    Deliver,        ///< 32.177: forced only for a pending download; one per suspension on an idle turn, as idle.
    DeliverQueries, ///< 32.177: forced for a pending download or query flush; one per suspension on an idle turn.
};

/// What the caller does with the fences, after its drain and with the word still unmet.
enum class Action : std::uint8_t {
    None,    ///< Nothing (and no second read of the word).
    Release, ///< ReleaseFences(false): release what the GPU finished, then read the word again.
    Force,   ///< ReleaseFences(true): wait for the GPU to finish all it was given, then read the word again.
};

/// Whether AtAcquire needs the fence manager's state (RasterizerInterface::PendingFenceWork): only "quiet" decides
/// with it, so the other modes do not pay for reading it.
[[nodiscard]] constexpr bool ReadsFenceWork(Mode mode) {
    return mode == Mode::Quiet || mode == Mode::Deliver || mode == Mode::DeliverQueries;
}

/// 32.177: the modes that decide by what is pending to deliver (their decisions are counted apart in the D5 line).
[[nodiscard]] constexpr bool Delivers(Mode mode) {
    return mode == Mode::Deliver || mode == Mode::DeliverQueries;
}

/// At the acquire method (Puller::ProcessSemaphoreTriggerMethod), the word unmet after the drain. `work`: the fence
/// manager's state read by the front after that drain (empty: the backend does not give it, or the mode does not read
/// it). Quiet skips the forced wait only for a state that is there and quiet, deliver for one without a pending download
/// (and deliver-queries without a pending query flush either); an absent state counts as pending.
[[nodiscard]] constexpr Action AtAcquire(Mode mode, const std::optional<VideoCommon::FenceWaitStats::FenceWork>& work) {
    switch (mode) {
    case Mode::Idle:
        return Action::Release;
    case Mode::Quiet:
        return work && VideoCommon::FenceWaitStats::IsQuiet(*work) ? Action::Release : Action::Force;
    case Mode::Deliver:
        return work && !VideoCommon::FenceWaitStats::DownloadPending(*work) ? Action::Release : Action::Force;
    case Mode::DeliverQueries:
        return work && !VideoCommon::FenceWaitStats::DownloadPending(*work) &&
                       !VideoCommon::FenceWaitStats::QueryFlushPending(*work)
                   ? Action::Release
                   : Action::Force;
    case Mode::Force:
        break;
    }
    return Action::Force;
}

/// The pending acquire's own state: whether this suspension already had its forced wait. Kept with the pending
/// acquire by the thread that runs the channel's methods and resumes it (the GPU thread's front).
class Suspension {
public:
    /// A new suspension starts: it owes its forced wait again.
    void Begin() {
        forced = false;
    }

    /// A check of the suspended acquire (Puller::CanResumeNativeAcquire), after its drain and with the word unmet.
    /// `idle`: the guest queue was empty on this turn of the front loop (nothing else to process).
    [[nodiscard]] Action OnCheck(Mode mode, bool idle) {
        if ((mode != Mode::Idle && !Delivers(mode)) || !idle) {
            // Force and quiet: before V1 a check neither waited nor released (quiet only changes the acquire). Idle
            // and deliver modes on a busy turn: the release most likely comes with the next guest command list.
            return Action::None;
        }
        if (!forced) {
            forced = true;
            return Action::Force;
        }
        return Action::Release;
    }

    [[nodiscard]] bool Forced() const {
        return forced;
    }

private:
    bool forced = false;
};

} // namespace Tegra::Engines::NativeAcquireFences

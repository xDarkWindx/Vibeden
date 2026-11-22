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
// deliver (FenceWaitStats::IsQuiet), and forces it otherwise or when the backend does not say.
// Pure: the caller (Tegra::Engines::Puller) does what the action says.
namespace Tegra::Engines::NativeAcquireFences {

enum class Mode : std::uint8_t {
    Idle,  ///< Not the default (V1.5): no forced wait at the acquire; one per suspension on an idle turn.
    Force, ///< The default, as before V1: the forced wait at every unmet acquire, none while suspended.
    Quiet, ///< V9.1: the forced wait at an unmet acquire unless no fence work is pending; none while suspended.
    /// XP-1 (docs/draw-path-plan.md 32.140, experiment): no forced wait; the fence release is posted to the back's ring
    /// at the acquire and once per suspension on an idle turn; the channel suspends.
    Posted,
};

/// What the caller does with the fences, after its drain and with the word still unmet.
enum class Action : std::uint8_t {
    None,    ///< Nothing (and no second read of the word).
    Release, ///< ReleaseFences(false): release what the GPU finished, then read the word again.
    Force,   ///< ReleaseFences(true): wait for the GPU to finish all it was given, then read the word again.
    Post,    ///< XP-1: post the fence release to the back (no wait, no second read): the channel suspends.
};

/// Whether AtAcquire needs the fence manager's state (RasterizerInterface::PendingFenceWork): only "quiet" decides
/// with it, so the other modes do not pay for reading it.
[[nodiscard]] constexpr bool ReadsFenceWork(Mode mode) {
    return mode == Mode::Quiet;
}

/// At the acquire method (Puller::ProcessSemaphoreTriggerMethod), the word unmet after the drain. `work`: the fence
/// manager's state read by the front after that drain (empty: the backend does not give it, or the mode does not read
/// it). Quiet skips the forced wait only for a state that is there and quiet; an absent state counts as pending.
[[nodiscard]] constexpr Action AtAcquire(Mode mode, const std::optional<VideoCommon::FenceWaitStats::FenceWork>& work) {
    switch (mode) {
    case Mode::Idle:
        return Action::Release;
    case Mode::Posted:
        return Action::Post;
    case Mode::Quiet:
        return work && VideoCommon::FenceWaitStats::IsQuiet(*work) ? Action::Release : Action::Force;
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
    /// `deferred_pending` (posted only, 32.143): releases wait in the fence manager for a fence nothing has made yet.
    [[nodiscard]] Action OnCheck(Mode mode, bool idle, bool deferred_pending = false) {
        if (mode == Mode::Posted) {
            // 32.143: posted asks for the fence at every idle turn and at every check that finds a release still
            // waiting for one (the poll's drain comes at most once per 1 ms with acquire_answer=direct, every poll
            // otherwise), not once per suspension: a release that waits for a fence nobody makes again never lands.
            forced = true;
            return idle || deferred_pending ? Action::Post : Action::None;
        }
        if (mode != Mode::Idle || !idle) {
            // Force and quiet: before V1 a check neither waited nor released (quiet only changes the acquire). Idle
            // mode on a busy turn: the release most likely comes with the next guest command list.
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

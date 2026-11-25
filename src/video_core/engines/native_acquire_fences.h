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
// without synchronising (V1.5). "force" waits at every unmet acquire, as before V1; "idle" (alone it breaks the image:
// V1.5) keeps the forced wait only for when the channel is suspended and the front has nothing else from the guest to
// process, once per suspension; "quiet" (V9.1) skips it only when the fence manager has nothing to deliver
// (FenceWaitStats::IsQuiet), and forces it otherwise or when the backend does not say. Since 32.202 idle is in effect
// only on a channel whose GPU writes arm read traps (EffectiveMode); elsewhere it is in effect as quiet. The default is
// idle since docs/draw-path-plan.md 32.215 (quiet before; Core::Policy).
// Pure: the caller (Tegra::Engines::Puller) does what the action says.
namespace Tegra::Engines::NativeAcquireFences {

enum class Mode : std::uint8_t {
    Idle,  ///< The default (32.215): no forced wait at the acquire; one per suspension on an idle turn.
    Force, ///< As before V1: the forced wait at every unmet acquire, none while suspended.
    Quiet, ///< V9.1: the forced wait at an unmet acquire unless no fence work is pending; none while suspended.
};

/// What the caller does with the fences, after its drain and with the word still unmet.
enum class Action : std::uint8_t {
    None,    ///< Nothing (and no second read of the word).
    Release, ///< ReleaseFences(false): release what the GPU finished, then read the word again.
    Force,   ///< ReleaseFences(true): wait for the GPU to finish all it was given, then read the word again.
};

/// Why the mode in effect at an acquire is not the policy's (docs/draw-path-plan.md 32.201 and 32.202).
enum class Fallback : std::uint8_t {
    None,          ///< The policy's mode is in effect.
    ReadBackFence, ///< Idle as quiet: native_read_back=fence, no read trap delivers what the forced wait did (V1.5).
    NotNative,     ///< Idle as quiet: the channel is not native, its GPU writes are copied back at fences, not trapped.
};

struct Effective {
    Mode mode;
    Fallback fallback;
};

/// The mode in effect at an acquire of a channel (32.202). Idle drops the forced wait that delivered GPU-written buffer
/// data to the guest before it read it; only the read traps (native_read_back other than fence) deliver it instead, and
/// they arm only for the writes of a native channel (MemoryManager::UsesNativeTiling, the opposite of
/// BufferCache::AsyncBufferDownloads). Without them idle is in effect as quiet. `read_back_traps`: the process-wide policy
/// arms traps; `native_channel`: the channel doing the acquire is native. Force and quiet are in effect as they are.
[[nodiscard]] constexpr Effective EffectiveMode(Mode mode, bool read_back_traps, bool native_channel) {
    if (mode != Mode::Idle) {
        return {mode, Fallback::None};
    }
    if (!read_back_traps) {
        return {Mode::Quiet, Fallback::ReadBackFence};
    }
    if (!native_channel) {
        return {Mode::Quiet, Fallback::NotNative};
    }
    return {Mode::Idle, Fallback::None};
}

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
    [[nodiscard]] Action OnCheck(Mode mode, bool idle) {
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

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

namespace Core::Timing {

/// Stops and joins a thread whose loop parks on auto-reset events (Common::Event) between checks of its stop token,
/// as CoreTiming's HostTiming does. The stop is requested BEFORE the events are set: a Set that came first could wake
/// the loop, which then rechecked a token not yet stopped, consumed the signal and parked again with nothing left to
/// wake it, and the join never returned (the boot hang of docs/draw-path-plan.md 32.211: CoreTiming::Reset joining
/// HostTiming parked in pause_event.Wait). With this order every wake after the Set sees the stop. A thread that is not
/// joinable (single core, or already stopped) is left alone and no event is set.
template <typename Thread, typename... Events>
void StopAndJoin(Thread& thread, Events&... events) {
    if (!thread.joinable()) {
        return;
    }
    thread.request_stop();
    (events.Set(), ...);
    thread.join();
}

} // namespace Core::Timing

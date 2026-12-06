// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <chrono>

namespace Common::Windows {

/// Returns the minimum (least precise) supported timer resolution in nanoseconds.
std::chrono::nanoseconds GetMinimumTimerResolution();

/// Returns the maximum (most precise) supported timer resolution in nanoseconds.
std::chrono::nanoseconds GetMaximumTimerResolution();

/// Returns the current timer resolution in nanoseconds.
std::chrono::nanoseconds GetCurrentTimerResolution();

/**
 * Sets the current timer resolution.
 *
 * @param timer_resolution Timer resolution in nanoseconds.
 *
 * @returns The current timer resolution.
 */
std::chrono::nanoseconds SetCurrentTimerResolution(std::chrono::nanoseconds timer_resolution);

/**
 * Sets the current timer resolution to the maximum supported timer resolution.
 *
 * @returns The current timer resolution.
 */
std::chrono::nanoseconds SetCurrentTimerResolutionToMaximum();

/// Sleep for one tick of the current timer resolution.
void SleepForOneTick();

/// High-resolution waitable timer (~0.5 ms precision independent of system timer resolution,
/// Windows 10 1803+), or nullptr when unavailable. Close with CloseWaitHandle.
void* CreateHighResolutionTimer();

/// Auto-reset event for waking WaitHighResolution early. Close with CloseWaitHandle.
void* CreateWakeEvent();

/// Signals an event returned by CreateWakeEvent (no-op for nullptr).
void SignalWakeEvent(void* wake_event);

/// Waits up to `ns` on `timer` or until `wake_event` is signalled. Returns false if the wait
/// could not be armed (caller falls back to its regular wait).
bool WaitHighResolution(void* timer, void* wake_event, std::chrono::nanoseconds ns);

void CloseWaitHandle(void* handle);

} // namespace Common::Windows

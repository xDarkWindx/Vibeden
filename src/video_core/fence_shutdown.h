// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <condition_variable>
#include <mutex>
#include <thread>

namespace VideoCommon {
// The stop predicate and the transition to waiting use the same mutex. Otherwise a stop
// notification between the predicate's false result and wait's unlock can be lost forever.
inline void StopFenceThread(std::jthread& thread, std::mutex& guard, std::condition_variable& cv) {
    {
        std::scoped_lock lock{guard};
        thread.request_stop();
    }
    cv.notify_all();
    thread.join();
}
} // namespace VideoCommon

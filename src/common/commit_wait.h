// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>

// Lote A of docs/architecture-plan.md 14 (A6; Fritchii 10ca7744): the pure decisions of the short wait at the Windows commit
// limit. A commit that fails with ERROR_COMMITMENT_LIMIT (1455) is often momentary (another process, or the pagefile
// growing): waiting 50 ms and trying again, up to 5 s, replaces a crash. No Win32 here; common/memory_detect.cpp owns the
// calls, the clock and the sleep. No allocation, no lock, no log.
namespace Common::CommitWait {

inline constexpr std::uint64_t RetryIntervalMs = 50;
inline constexpr std::uint64_t MaxWaitMs = 5000;
/// operator new failed with this much commit left or more: the failure is not the commit limit, waiting will not help.
inline constexpr std::uint64_t MaxRetryCommitRoom = std::uint64_t{4} << 30;
/// Two failures of operator new further apart than this are separate incidents: the 5 s window starts again.
inline constexpr std::uint64_t WindowResetGapMs = 250;

/// The Win32 errors that mean "no commit available right now": ERROR_COMMITMENT_LIMIT, ERROR_NOT_ENOUGH_MEMORY,
/// ERROR_OUTOFMEMORY, ERROR_NO_SYSTEM_RESOURCES, ERROR_COMMITMENT_MINIMUM.
[[nodiscard]] constexpr bool IsOutOfCommitError(std::uint32_t error) {
    return error == 1455 || error == 8 || error == 14 || error == 1450 || error == 1454;
}

struct Outcome {
    bool success{};
    std::uint32_t error{};     ///< the last error when !success (0 on success)
    std::uint64_t waited_ms{}; ///< the sum of the sleeps taken
};

/// Runs `attempt` (returns 0 on success, else the Win32 error); on an out-of-commit error sleeps RetryIntervalMs through
/// `sleep_ms` and tries again, until MaxWaitMs of sleeping is spent. Any other error ends it at once. The wait is counted
/// by the sleeps requested, so the loop is deterministic under test.
template <typename Attempt, typename Sleep>
[[nodiscard]] Outcome CommitWaitLoop(Attempt&& attempt, Sleep&& sleep_ms) {
    Outcome outcome{};
    for (;;) {
        const std::uint32_t error = attempt();
        if (error == 0) {
            outcome.success = true;
            outcome.error = 0;
            return outcome;
        }
        outcome.error = error;
        if (!IsOutOfCommitError(error) || outcome.waited_ms >= MaxWaitMs) {
            return outcome;
        }
        sleep_ms(RetryIntervalMs);
        outcome.waited_ms += RetryIntervalMs;
    }
}

/// The std::new_handler's window (A6-B3): one per thread (thread_local in the caller, so no shared state, no lock, no
/// allocation). Step says Retry (the handler returns and operator new tries again) or GiveUp (the handler throws
/// std::bad_alloc: a handler that returns without having freed memory must not be asked forever).
class NewHandlerWindow {
public:
    enum class Decision : std::uint8_t { Retry, GiveUp };

    [[nodiscard]] Decision Step(std::uint64_t now_ms, std::optional<std::uint64_t> commit_room) {
        if (!commit_room || *commit_room > MaxRetryCommitRoom) {
            active = false; // not a commit limit, or unknown: nothing to wait for
            return Decision::GiveUp;
        }
        if (!active || now_ms < last_ms || now_ms - last_ms > WindowResetGapMs) {
            first_ms = now_ms;
            active = true;
        }
        if (now_ms - first_ms >= MaxWaitMs) {
            active = false; // the next incident gets a fresh window
            return Decision::GiveUp;
        }
        last_ms = now_ms;
        return Decision::Retry;
    }

private:
    std::uint64_t first_ms{};
    std::uint64_t last_ms{};
    bool active{};
};

} // namespace Common::CommitWait

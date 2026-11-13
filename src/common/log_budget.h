// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <cstdint>

// Smell-D4 (docs/history/code-smells-2026-11-12.md 6; decided in docs/native-shader-gaps.md S15.57): the log limiters
// were function statics that outlived the game, so a second game in the same process did not get its "first 8"
// warnings. A LogBudget keeps its count with the session generation it belongs to, and starts again when the
// generation changes. The generation goes up in BackStats::BeginSession, which System calls before any producer of a
// game exists, so no budget is in use while it changes. Pure on purpose (atomics only).
namespace Common {

/// The current log session; 0 until the first game.
inline std::atomic<std::uint32_t> log_session_generation{0};

/// A new game: every LogBudget starts again on its next use. Only while no producer runs.
inline void BeginLogSession() {
    log_session_generation.fetch_add(1, std::memory_order_relaxed);
}

class LogBudget {
public:
    /// The first `first` occurrences of a session are logged, then every power of two.
    constexpr explicit LogBudget(std::uint32_t first_ = 8) : first{first_} {}

    struct Note {
        std::uint64_t total; ///< occurrences in this session, this one included
        bool log;            ///< whether to write this one
    };

    /// Counts one occurrence in `generation` (the current session unless a test says otherwise).
    Note Next(std::uint32_t generation = log_session_generation.load(std::memory_order_relaxed)) {
        std::uint64_t state = packed.load(std::memory_order_relaxed);
        for (;;) {
            const bool same = static_cast<std::uint32_t>(state >> 32) == generation;
            const std::uint32_t count = same ? static_cast<std::uint32_t>(state) : 0;
            const std::uint32_t next_count = count == UINT32_MAX ? count : count + 1;
            const std::uint64_t next = (std::uint64_t{generation} << 32) | next_count;
            if (packed.compare_exchange_weak(state, next, std::memory_order_relaxed)) {
                const std::uint64_t total = next_count;
                return {total, total <= first || (total & (total - 1)) == 0};
            }
        }
    }

private:
    std::atomic<std::uint64_t> packed{}; ///< generation in the high word, count in the low word
    std::uint32_t first;
};

} // namespace Common

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>

#include "common/common_types.h"

namespace VideoCommon {

/// The mapping generation of one GPU address space (docs/gpu-contract-inventory.md 7.9.37, P1). It only grows, and it
/// moves twice for every change of the page table: once when the change starts and once after its last write.
///
/// Writer protocol: every writer of the page table holds a ChangeScope for the whole change. MemoryManager::Map,
/// MapSparse and Unmap open it right after taking the command map mutex (when it exists), so that the exit bump lands
/// before the mutex is released. The exit bump uses release order: a reader that sees its value also sees the table
/// writes before it.
///
/// Reader protocol, for a result derived from the table and kept for later:
///   1. Read() BEFORE reading any entry of the table;
///   2. keep the result together with that value;
///   3. accept the kept result later only if a new Read() returns the same value.
/// A change that started before or during the computation ends with a bump after it, so the kept value never matches
/// again; a change that ended before step 1 was published by the release/acquire pair.
///
/// What this does not do (inventory 7.9-D22): the entries of the table are still written without atomics by the
/// service threads while other threads may read them. A result read in the middle of a change does not survive the
/// change, but the read itself remains as inherited; this is not a fix of that race.
class MapGeneration {
public:
    /// Held by a writer of the page table for the whole change. Bumps on entry and again on exit (also on an early
    /// return or an exception).
    class [[nodiscard]] ChangeScope {
    public:
        explicit ChangeScope(MapGeneration& generation_) noexcept : generation{generation_} {
            generation.Bump();
        }
        ~ChangeScope() {
            generation.Bump();
        }
        ChangeScope(const ChangeScope&) = delete;
        ChangeScope& operator=(const ChangeScope&) = delete;
        ChangeScope(ChangeScope&&) = delete;
        ChangeScope& operator=(ChangeScope&&) = delete;

    private:
        MapGeneration& generation;
    };

    /// True when `value` (from Read) names a table with no change in progress. The value starts at 1 and every change
    /// adds two (entry and exit), so a quiet table is odd and a change in progress is even. Readers ask here instead of
    /// testing parity themselves (PD2-E4-B5).
    [[nodiscard]] static constexpr bool Stable(u64 value) noexcept {
        return (value & 1) == (kInitial & 1);
    }

    [[nodiscard]] u64 Read() const noexcept {
        return value.load(std::memory_order_acquire);
    }

    [[nodiscard]] ChangeScope Change() noexcept {
        return ChangeScope{*this};
    }

private:
    void Bump() noexcept {
        value.fetch_add(1, std::memory_order_release);
    }

    static constexpr u64 kInitial = 1;
    std::atomic<u64> value{kInitial};
};

} // namespace VideoCommon

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// docs/draw-path-plan.md 32.11-32.13 (PD2-E5-T1): the pure plan of the texture cache's framebuffer removals.
// TextureCache::UnmapMemory runs on a CPU core (and, at shutdown, the emulation control thread), neither of which owns
// the scheduler. Removing a framebuffer flushes the scheduler's deferred clear, which holds a pointer to that very
// Framebuffer: from a third thread that is a race with E and R. So that path only *defers*: the key leaves the lookup map
// and the id is recorded here, the object staying in its slot; the thread that owns the scheduler drains the plan
// (flush first, then the objects move to the delayed destruction ring) before it creates a framebuffer and before the
// ring ticks. Everything runs under the texture cache's mutex: no lock here.
namespace VideoCommon {

/// How a removal treats the scheduler's deferred clear. Flush (the default, E and R): flush it now and sentence the object.
/// Defer (UnmapMemory only): leave the object in its slot and record it for DrainPendingFramebufferRemovals.
enum class FramebufferRemoval : std::uint8_t { Flush, Defer };

template <typename Id>
class PendingRemovalPlan {
public:
    void Defer(Id id) {
        ids.push_back(id);
    }

    [[nodiscard]] bool Empty() const noexcept {
        return ids.empty();
    }

    [[nodiscard]] std::size_t Size() const noexcept {
        return ids.size();
    }

    /// Empty: returns 0 after one check, calling nothing (the scheduler is not touched). Otherwise `flush()` once, then
    /// `sentence(id)` for each recorded id in the order they were deferred, then the plan is empty. Returns how many.
    template <typename Flush, typename Sentence>
    std::size_t Drain(Flush&& flush, Sentence&& sentence) {
        if (ids.empty()) {
            return 0;
        }
        flush();
        const std::size_t count = ids.size();
        for (const Id id : ids) {
            sentence(id);
        }
        ids.clear();
        return count;
    }

private:
    std::vector<Id> ids;
};

} // namespace VideoCommon

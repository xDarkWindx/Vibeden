// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/draw-path-plan.md 11 items 3 and 5 (E2a): what the guest thread of Memory::Impl::HandleRasterizerWrite does before
// it asks the rasterizer (OnCPUWrite, under the buffer cache lock). Pure, so the decision has a test; the only effects
// are the callers'.
//
// - held_write_answer=lock (the policy default): the query is never made, and the plan is the one of before the policy:
//   ask unless the write is on the page this core last had held (`last_address`), and remember the page on a held answer.
// - held_write_answer=mirror: the rasterizer's mirror is asked first, without a lock. Covered (every page of the write has
//   its bit): held, nothing is asked. Not covered: the lock is asked as before. In both, `last_address` is neither read
//   nor written (item 5). A renderer without the mirror answers NoMirror and the write is planned as with `lock`.

#include <cstdint>

namespace VideoCommon {

/// What RasterizerInterface::QueryHeldWriteMirror answers.
enum class HeldMirrorAnswer : std::uint8_t {
    NoMirror,   ///< this renderer keeps no mirror, or the policy is `lock`: ask the lock
    NotCovered, ///< the mirror asserts nothing for the range: ask the lock
    Covered,    ///< every page of the range has its bit: the answer of OnCPUWrite would be "held"
};

struct HeldWritePlan {
    bool ask_locked{};    ///< call OnCPUWrite (the lock); false: the write is held
    bool remember_page{}; ///< after a held answer from the lock, store the page in last_address
    bool operator==(const HeldWritePlan&) const = default;
};

/// `query` is called at most once and only with `policy_mirror`: with `lock` the mirror is never read.
template <class Query>
[[nodiscard]] constexpr HeldWritePlan PlanHeldWrite(bool policy_mirror, bool same_page_as_last_held, Query&& query) {
    if (policy_mirror) {
        switch (query()) {
        case HeldMirrorAnswer::Covered:
            return {.ask_locked = false, .remember_page = false};
        case HeldMirrorAnswer::NotCovered:
            return {.ask_locked = true, .remember_page = false};
        case HeldMirrorAnswer::NoMirror:
            break;
        }
    }
    return {.ask_locked = !same_page_as_last_held, .remember_page = true};
}

} // namespace VideoCommon

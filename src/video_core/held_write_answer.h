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
// - held_write_answer=collect-clean|collect-all (EXP35, docs/critical-path-study.md 10.53 item 2 and 10.54): a write the
//   mirror does not cover is also answered Covered, with no lock, when CollectsWithoutLock says so; it is collected like
//   a held write and applied at the next InvalidateGPUCache. Declared window: a page that is not GPU-modified and is
//   written in the middle of a list is seen by the GPU only at the next InvalidateGPUCache (OnCPUWrite applied it at once).

#include <cstdint>

namespace VideoCommon {

/// What RasterizerInterface::QueryHeldWriteMirror answers.
enum class HeldMirrorAnswer : std::uint8_t {
    NoMirror,   ///< this renderer keeps no mirror, or the policy is `lock`: ask the lock
    NotCovered, ///< the mirror asserts nothing for the range: ask the lock
    Covered,    ///< every page of the range has its bit: the answer of OnCPUWrite would be "held"
    /// EXP35 (collect-*, docs/critical-path-study.md 10.65.1 piece 4): collected without the lock as Covered, and the page
    /// is clean (no GPU-written bit, no list page, the list consumer on): the guest core may hold a write that fits in the
    /// page as the whole page (GPUDirtyMemoryManager::CollectPage) and memoize it (core/clean_page_memo.h).
    CoveredClean,
};

/// held_write_answer beyond `mirror`: which writes the rasterizer collects without the lock when the mirror does not
/// cover them (Core::Policy::HeldWriteAnswer takes the same values from CollectClean on).
enum class CollectMode : std::uint8_t {
    Off = 0,   ///< lock and mirror: nothing is collected without the mirror's bit
    Clean = 1, ///< collect-clean
    All = 2,   ///< collect-all
};

/// Whether a write the mirror did not cover is collected without the lock. `gpu_written` and `listed` are called only when
/// needed, in that order of need: `listed` first (a list page always takes the lock, in every mode: OnCPUWrite counts the
/// overwrite of a list's words and the front's snapshot generation moves there, 15.59 and 15.66), then `gpu_written` for
/// Clean. `addr == 0` or `size == 0` is never collected (OnCPUWrite is not asked for it either). Clean also needs the
/// list consumer on: without lists nothing marks the GPU-written pages and the bitmap would say "clean" for every page.
template <class GpuWritten, class Listed>
[[nodiscard]] constexpr bool CollectsWithoutLock(CollectMode mode, bool lists_active, std::uint64_t address,
                                                 std::uint64_t size, GpuWritten&& gpu_written, Listed&& listed) {
    if (mode == CollectMode::Off || address == 0 || size == 0) {
        return false;
    }
    if (mode == CollectMode::Clean && !lists_active) {
        return false;
    }
    if (listed()) {
        return false;
    }
    return mode == CollectMode::All || !gpu_written();
}

/// docs/critical-path-study.md 10.65.1 piece 4: whether a write CollectsWithoutLock collected is on a clean page, the only
/// kind the clean-page memo holds whole. collect-clean collected it only clean; collect-all reads the GPU-written bits here,
/// and only with the list consumer on (without it nothing marks them: every page would read clean). `gpu_written` is called
/// at most once, and only for collect-all.
template <class GpuWritten>
[[nodiscard]] constexpr bool CollectedIsClean(CollectMode mode, bool lists_active, GpuWritten&& gpu_written) {
    switch (mode) {
    case CollectMode::Clean:
        return true;
    case CollectMode::All:
        return lists_active && !gpu_written();
    case CollectMode::Off:
        break;
    }
    return false;
}

/// docs/critical-path-study.md 10.65.1 piece 4: a range a Gather delivers is a page CollectPage queued when it is exactly one
/// aligned 4 KiB page; a transformation of the dirty manager covers 2 KiB at most (GPUDirtyMemoryManager).
[[nodiscard]] constexpr bool IsWholeCleanPage(std::uint64_t address, std::uint64_t size) {
    return size == 4096 && (address & 4095) == 0;
}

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
        case HeldMirrorAnswer::CoveredClean:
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

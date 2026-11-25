// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <set>

#include "common/common_types.h"

// docs/draw-path-plan.md 32.182 (policy native_read_back=trap, experiment; port of Memory::RasterizerArmReadTraps,
// DisarmReadTraps and ProtectArmedPages of xLichx 1d471c6, src/core/memory.cpp): the core's side of the read traps. Pure
// bookkeeping of guest pages (page numbers, not addresses); Core::Memory holds one under its own mutex and does the
// protection through the callbacks. The tests drive it alone (src/tests/core/read_trap_pages.cpp).
namespace Core::Memory::ReadTraps {

/// Whether the core protects armed pages itself (selective protection): only with reactive flushing off, since its
/// blanket protection already traps every read of a cached page; only with a fastmem arena, where the JIT reads the host
/// pages directly; never under NCE, where every fault is taken as a write (as the reference).
[[nodiscard]] constexpr bool SelectiveProtection(bool active, bool reactive_flushing, bool fastmem, bool nce) {
    return active && !reactive_flushing && fastmem && !nce;
}

/// Whether a read of a cached page goes to the rasterizer (HandleRasterizerDownload): always, unless the core protects
/// only the armed pages and none under the read is armed. With selective protection a read of an unarmed cached page
/// still reaches the slow path when its instruction left fastmem, and is served from guest memory as reactive flushing
/// off does today.
[[nodiscard]] constexpr bool AsksRasterizer(bool selective, bool armed) {
    return !selective || armed;
}

/// The guest pages armed and not read since (selective protection only).
class Pages {
public:
    /// Arms pages [first, end). Pages already armed and pages `is_cached(page)` refuses are left out; `protect(first, count)`
    /// is called for each run of pages newly armed, in order. Returns how many pages it armed.
    template <typename IsCached, typename Protect>
    u64 Arm(u64 first, u64 end, IsCached&& is_cached, Protect&& protect) {
        u64 run_first = 0;
        u64 run_count = 0;
        u64 armed_now = 0;
        const auto flush = [&] {
            if (run_count != 0) {
                protect(run_first, run_count);
                run_count = 0;
            }
        };
        for (u64 page = first; page < end; ++page) {
            if (!is_cached(page) || !pages.insert(page).second) {
                flush();
                continue;
            }
            if (run_count == 0) {
                run_first = page;
            }
            ++run_count;
            ++armed_now;
        }
        flush();
        count.store(pages.size(), std::memory_order_relaxed);
        return armed_now;
    }

    /// Whether a page of [first, end) is armed.
    [[nodiscard]] bool Armed(u64 first, u64 end) const {
        const auto it = pages.lower_bound(first);
        return it != pages.end() && *it < end;
    }

    /// A read of pages [first, end) reached the rasterizer: each armed page among them is given back its read permission
    /// (`unprotect(page)`) and leaves the set. Returns how many.
    template <typename Unprotect>
    u64 Disarm(u64 first, u64 end, Unprotect&& unprotect) {
        u64 disarmed = 0;
        auto it = pages.lower_bound(first);
        while (it != pages.end() && *it < end) {
            unprotect(*it);
            it = pages.erase(it);
            ++disarmed;
        }
        count.store(pages.size(), std::memory_order_relaxed);
        return disarmed;
    }

    /// Pages [first, end) were cached again with read permission: the armed ones among them lose it again
    /// (`protect(page)`). Returns how many.
    template <typename Protect>
    u64 Reprotect(u64 first, u64 end, Protect&& protect) const {
        u64 protected_pages = 0;
        for (auto it = pages.lower_bound(first); it != pages.end() && *it < end; ++it) {
            protect(*it);
            ++protected_pages;
        }
        return protected_pages;
    }

    /// The armed pages, readable without the owner's mutex (relaxed: a reader that sees a stale zero skips a page armed
    /// at the same time, which is a read racing the GPU write that armed it).
    [[nodiscard]] u64 Count() const {
        return count.load(std::memory_order_relaxed);
    }

private:
    std::set<u64> pages;
    std::atomic<u64> count{};
};

} // namespace Core::Memory::ReadTraps

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <bit>

#include "common/common_types.h"

// docs/draw-path-plan.md 32.182 (policy native_read_back=trap, experiment; port of Memory::RasterizerArmReadTraps,
// DisarmReadTraps and ProtectArmedPages of xLichx 1d471c6, src/core/memory.cpp): the core's side of the read traps. Pure
// bookkeeping of guest pages (page numbers, not addresses); Core::Memory holds one and does the protection through the
// callbacks. The tests drive it alone (src/tests/core/read_trap_pages.cpp).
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

/// docs/critical-path-study.md 10.164 (policy guest_read_protection, same values and order): who stops a guest read of a
/// cached page. Blanket: every cached page traps every read (reactive flushing), today's path. Owner: only pages with a GPU
/// owner (critical-path-study.md 10.231 GR2). Verify: blanket, with the owner map kept in shadow and compared.
enum class Protection : u8 { Blanket = 0, Owner = 1, Verify = 2 };

/// docs/critical-path-study.md 10.231 (GR2): whether the core protects armed pages itself in `mode` — either legacy
/// selective protection (reactive flushing off) or owner mode (reactive flushing on, fastmem, not NCE).
[[nodiscard]] constexpr bool SelectiveProtectionFor(Protection mode, bool active, bool reactive_flushing, bool fastmem,
                                                    bool nce) {
    if (mode == Protection::Owner) {
        return active && fastmem && !nce;
    }
    return SelectiveProtection(active, reactive_flushing, fastmem, nce);
}

/// Why the protection in effect is not the one asked for.
enum class ProtectionFallback : u8 {
    None,                ///< the mode asked for runs
    NonVulkanBackend,    ///< non-Vulkan backend runs native_read_back as fence (critical-path-study.md 10.234 GR2-B2)
    NoReadTraps,         ///< native_read_back=fence: no owner arms anything (10.168 GR-B3 b)
    ReactiveFlushingOff, ///< no blanket protection to keep or to compare against (selective protection runs instead)
    Nce,                 ///< NCE takes every fault as a write (critical-path-study.md 10.231, 10.234 GR2-B2)
    NoFastmem,           ///< no fastmem arena on this process: every cached read is a callback (10.231, 10.234 GR2-B2)
};

struct EffectiveProtection {
    Protection mode;
    ProtectionFallback fallback;
};

/// docs/critical-path-study.md 10.164 with 10.168 GR-B3 (b), 10.231 and 10.234 GR2-B2: the protection in effect for the
/// policy `requested`, with backend (`vulkan`), effective `read_traps`, `reactive_flushing`, `fastmem` (real per-process
/// arena in Core::Memory, setting in caches) and `nce`. Core, TextureCache and RasterizerVulkan decide with the same call.
[[nodiscard]] constexpr EffectiveProtection DecideProtection(Protection requested, bool read_traps,
                                                             bool reactive_flushing, bool vulkan, bool fastmem,
                                                             bool nce) {
    if (requested == Protection::Blanket) {
        return {Protection::Blanket, ProtectionFallback::None};
    }
    if (!vulkan) {
        return {Protection::Blanket, ProtectionFallback::NonVulkanBackend};
    }
    if (!read_traps) {
        return {Protection::Blanket, ProtectionFallback::NoReadTraps};
    }
    if (!reactive_flushing) {
        return {Protection::Blanket, ProtectionFallback::ReactiveFlushingOff};
    }
    if (requested == Protection::Owner && nce) {
        return {Protection::Blanket, ProtectionFallback::Nce};
    }
    if (requested == Protection::Owner && !fastmem) {
        return {Protection::Blanket, ProtectionFallback::NoFastmem};
    }
    return {requested, ProtectionFallback::None};
}

/// Who armed a page (the sites of 10.164 "Quem arma", items 1 and 2).
enum class Owner : u8 {
    Buffer, ///< BufferCache::ArmReadTraps: a GPU write of a native channel
    Image,  ///< TextureCache: an image that became GPU-modified without forced_flushed
};

/// The verify of one GetFlushArea call (10.168 GR-B5): what it found against whether a page under the read was armed
/// before the read disarmed it.
enum class Verdict : u8 {
    NotFound, ///< nothing to flush
    Agree,    ///< a flush on the read's pages, and the map had one of them armed
    Disagree, ///< a flush on the read's pages and nothing armed: the owner mode would have served stale bytes
    Beside,   ///< buffer bytes to flush only elsewhere in the area (an image's); the owner mode need not have stopped
};

[[nodiscard]] constexpr Verdict JudgeRead(bool found_on_read, bool found_beside, bool armed_before) {
    if (found_on_read) {
        return armed_before ? Verdict::Agree : Verdict::Disagree;
    }
    return found_beside ? Verdict::Beside : Verdict::NotFound;
}

/// The core's read sites of a cached page that call HandleRasterizerDownload (10.168 GR-B3 a: all of them decide through
/// SiteAsksRasterizer).
enum class ReadSite : u8 {
    Value,           ///< Read<T> (the JIT's slow path and the HLE's typed reads)
    Block,           ///< ReadBlockImpl
    Copy,            ///< CopyBlock's source
    Acquire,         ///< Read32Acquire
    CacheInvalidate, ///< InvalidateDataCache (dc ivac)
};

/// 10.168 GR-B3 (a): whether a read of a cached page at `site` asks the rasterizer, `armed()` saying whether a page under
/// it is armed (asked only when the answer depends on it). Owner: only over an armed page, at every site. Blanket and
/// verify keep today's path: Read<T> asks unless selective protection left the page unarmed; the other sites always ask.
template <typename Armed>
[[nodiscard]] constexpr bool SiteAsksRasterizer(Protection mode, bool selective, ReadSite site, Armed&& armed) {
    if (mode == Protection::Owner) {
        return armed();
    }
    if (site != ReadSite::Value || !selective) {
        return true;
    }
    return AsksRasterizer(selective, armed());
}

/// The runs of guest pages behind device pages [first, end) (port of DeviceMemoryManager::ArmReadTraps of xLichx 1d471c6,
/// which walks them as UpdatePagesCachedCountNoLock does): `backing(device_page)` gives {process, guest page}, guest page 0
/// meaning no CPU backing (skipped: nothing to trap there); `on_run(process, first_guest_page, count)` runs for each run of
/// consecutive guest pages of one process, in device order. The arm and, since docs/critical-path-study.md 10.178 GR-B6,
/// the disarm of a read's area (a device range, whose guest pages need not be contiguous) walk through it.
template <typename Backing, typename OnRun>
void ForEachGuestRun(u64 first, u64 end, Backing&& backing, OnRun&& on_run) {
    using Process = decltype(backing(first).first);
    Process run_process{};
    u64 run_begin = 0;
    u64 run_pages = 0;
    const auto release = [&] {
        if (run_pages != 0) {
            on_run(run_process, run_begin, run_pages);
        }
        run_pages = 0;
    };
    for (u64 page = first; page < end; ++page) {
        const auto [process, guest_page] = backing(page);
        if (guest_page == 0) {
            release();
            continue;
        }
        if (run_pages == 0 || process != run_process || guest_page != run_begin + run_pages) {
            release();
            run_process = process;
            run_begin = guest_page;
        }
        ++run_pages;
    }
    release();
}

/// docs/critical-path-study.md 10.168 GR-B2 (recache row): RasterizerMarkRegionCached gave cached pages a permission
/// (read, with reactive flushing off) while the traps are on: the armed ones among them lose it again (PageMap::Reprotect,
/// under the mutex), or a fastmem read of an armed page would skip its flush.
[[nodiscard]] constexpr bool ReprotectAfterCache(bool traps, bool cached, bool gives_permission) {
    return traps && cached && gives_permission;
}

/// docs/critical-path-study.md 10.164 with 10.168 item 1 (GR1): the armed guest pages as one bit per page of the
/// process's address space (39 bits: 2^27 pages, 16 MiB of bits), in memory reserved once and committed on demand
/// (`Words`: Reset(word_count), Load(word) and At(word), the second committing). Every mutation runs under the owner's
/// mutex (read_trap_mutex); only Armed, Count and Generation are read without it (10.168 GR-B2). States of a page with
/// selective protection: (0, read) at rest and (1, none) armed; (1, read) only between the protection of a recache and its
/// Reprotect; (0, none) never outside the mutex.
template <typename Words>
class PageMap {
public:
    struct ArmResult {
        u64 armed{};   ///< pages that went from 0 to 1
        u64 outside{}; ///< pages of the range past the map, not armed
    };
    struct AreaResult {
        u64 disarmed{}; ///< pages that went from 1 to 0
        bool refused{}; ///< an arm ran since `generation_seen`: nothing disarmed (one flush more, never one less)
    };

    /// A map of `page_count` pages with nothing armed, on fresh storage (zero pages, no store into atomics: 10.177 GR-D6).
    /// Not concurrent with anything: the owner calls it before the process runs.
    void Reset(u64 page_count) {
        words.Reset((page_count + 63) / 64);
        pages = page_count;
        count.store(0, std::memory_order_relaxed);
        generation.store(0, std::memory_order_relaxed);
    }

    /// Arms pages [first, end), in the order of 10.168 GR-B2: `bump()` (the cores drop the read areas they keep); each page
    /// `is_cached(page)` accepts and not armed goes from 0 to 1; with `protects`, `protect(first, count)` for each run of
    /// pages just armed, in order, after their bits; then `bump()` again if one did. Pages past the map are counted in
    /// `outside` and left out. Every call moves Generation, whether a page changed or not (a GPU write arrived there).
    template <typename IsCached, typename Protect, typename Bump>
    ArmResult Arm(u64 first, u64 end, IsCached&& is_cached, bool protects, Protect&& protect, Bump&& bump) {
        ArmResult result{};
        generation.fetch_add(1, std::memory_order_release);
        bump();
        if (end > pages) {
            result.outside = end - (first > pages ? first : pages);
            end = first > pages ? first : pages;
        }
        u64 run_first = 0;
        u64 run_count = 0;
        const auto flush = [&] {
            if (run_count != 0) {
                if (protects) {
                    protect(run_first, run_count);
                }
                run_count = 0;
            }
        };
        for (u64 page = first; page < end; ++page) {
            if (!is_cached(page) || !SetBit(page)) {
                flush();
                continue;
            }
            if (run_count == 0) {
                run_first = page;
            }
            ++run_count;
            ++result.armed;
        }
        flush();
        if (result.armed != 0) {
            count.fetch_add(result.armed, std::memory_order_relaxed);
            if (protects) {
                bump();
            }
        }
        return result;
    }

    /// Whether a page of [first, end) is armed. Without the mutex: a reader that sees a stale zero skips a page armed at
    /// the same time, which is a read racing the GPU write that armed it (said in Core::Memory::RasterizerArmReadTraps).
    [[nodiscard]] bool Armed(u64 first, u64 end) const {
        if (end > pages) {
            end = pages;
        }
        while (first < end) {
            const u64 word = first >> 6;
            const u64 low = first & 63;
            const u64 high = (end - (word << 6)) < 64 ? (end - (word << 6)) : 64;
            const u64 mask = (high == 64 ? ~u64{0} : ((u64{1} << high) - 1)) & ~((u64{1} << low) - 1);
            if ((words.Load(word) & mask) != 0) {
                return true;
            }
            first = (word + 1) << 6;
        }
        return false;
    }

    /// A read of pages [first, end) reached the rasterizer: each armed page among them goes from 1 to 0 and then gets its
    /// read permission back (`unprotect(page)`, only for the pages that changed). Returns how many.
    template <typename Unprotect>
    u64 Disarm(u64 first, u64 end, Unprotect&& unprotect) {
        u64 disarmed = 0;
        ForEachArmed(first, end, [&](u64 page) {
            ClearBit(page);
            unprotect(page);
            ++disarmed;
        });
        count.fetch_sub(disarmed, std::memory_order_relaxed);
        return disarmed;
    }

    /// 10.168 GR-B4 (3) with 10.178 GR-B6: the area the rasterizer handed back for a read (in guest pages, one run of it)
    /// is disarmed as Disarm does only when no arm ran since the reader took `generation_seen` (before OnCPURead): an arm
    /// in between may be a GPU write the flush did not see, and its pages stay armed.
    template <typename Unprotect>
    AreaResult DisarmArea(u64 first, u64 end, u64 generation_seen, Unprotect&& unprotect) {
        if (generation.load(std::memory_order_relaxed) != generation_seen) {
            return {.disarmed = 0, .refused = true};
        }
        return {.disarmed = Disarm(first, end, unprotect), .refused = false};
    }

    /// Pages [first, end) were cached again with read permission: the armed ones among them lose it again
    /// (`protect(page)`). Returns how many.
    template <typename Protect>
    u64 Reprotect(u64 first, u64 end, Protect&& protect) const {
        u64 protected_pages = 0;
        ForEachArmed(first, end, [&](u64 page) {
            protect(page);
            ++protected_pages;
        });
        return protected_pages;
    }

    /// Each contiguous run of unarmed pages in [first, end), in order (`on_run(run_first, run_pages)`).
    /// Used under the owner's mutex when caching a region with selective protection so already-armed pages never
    /// transiently regain read permission.
    template <typename OnRun>
    void ForEachUnarmedRun(u64 first, u64 end, OnRun&& on_run) const {
        if (first >= end) {
            return;
        }
        u64 run_first = first;
        u64 run_pages = 0;
        const auto flush = [&] {
            if (run_pages != 0) {
                on_run(run_first, run_pages);
                run_pages = 0;
            }
        };
        const u64 limit = end > pages ? pages : end;
        for (u64 page = first; page < limit; ++page) {
            if (Armed(page, page + 1)) {
                flush();
                continue;
            }
            if (run_pages == 0) {
                run_first = page;
            }
            ++run_pages;
        }
        if (end > limit) {
            const u64 tail_first = first > limit ? first : limit;
            if (run_pages == 0) {
                run_first = tail_first;
            }
            run_pages += end - tail_first;
        }
        flush();
    }

    /// 10.168 GR-B4: pages [first, end) left the rasterizer's cache or the address space (their page table entries are no
    /// longer RasterizerCachedMemory): their bits go to 0, with no protection call (the caller set the permissions).
    /// Returns how many were armed.
    u64 Clear(u64 first, u64 end) {
        u64 cleared = 0;
        ForEachArmed(first, end, [&](u64 page) {
            ClearBit(page);
            ++cleared;
        });
        count.fetch_sub(cleared, std::memory_order_relaxed);
        return cleared;
    }

    /// The armed pages, readable without the mutex (relaxed, as Armed).
    [[nodiscard]] u64 Count() const {
        return count.load(std::memory_order_relaxed);
    }

    /// Moved by every Arm, before its bits; read by a reader before OnCPURead and given back to DisarmArea.
    [[nodiscard]] u64 Generation() const {
        return generation.load(std::memory_order_acquire);
    }

    [[nodiscard]] u64 PageCount() const {
        return pages;
    }

private:
    /// 0 to 1; false when it was 1 already. Under the mutex: the load and the store do not race another writer.
    bool SetBit(u64 page) {
        std::atomic<u64>& word = words.At(page >> 6);
        const u64 mask = u64{1} << (page & 63);
        const u64 old = word.load(std::memory_order_relaxed);
        if ((old & mask) != 0) {
            return false;
        }
        word.store(old | mask, std::memory_order_release);
        return true;
    }

    void ClearBit(u64 page) {
        std::atomic<u64>& word = words.At(page >> 6);
        word.store(word.load(std::memory_order_relaxed) & ~(u64{1} << (page & 63)), std::memory_order_release);
    }

    /// Each armed page of [first, end), in order; `func` may clear the page it is given.
    template <typename Func>
    void ForEachArmed(u64 first, u64 end, Func&& func) const {
        if (end > pages) {
            end = pages;
        }
        for (u64 page = first; page < end;) {
            const u64 word = page >> 6;
            u64 bits = words.Load(word) >> (page & 63);
            if (bits == 0) {
                page = (word + 1) << 6;
                continue;
            }
            page += static_cast<u64>(std::countr_zero(bits));
            if (page >= end) {
                break;
            }
            func(page);
            ++page;
        }
    }

    Words words{};
    u64 pages{};
    std::atomic<u64> count{};
    std::atomic<u64> generation{};
};

} // namespace Core::Memory::ReadTraps

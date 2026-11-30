// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// docs/critical-path-study.md 10.113 [B3], a ceiling experiment behind EDEN_VOLATILE_PAGES (off by default):
// a buffer page the guest rewrites about once per frame costs one trip through buffer_cache.mutex per frame on a guest
// thread (the write traps, OnCPUWrite untracks it, the next upload protects it again). A page that reached the lock at
// least PassagesToAdmit times within Window, and that the GPU never wrote, is "volatile" for Lifetime: the buffer cache
// uploads it but leaves it CPU-modified and untracked (WordManager::ForEachModifiedRange), so the guest's writes stay on
// the fast path. Mode 2 limits how often each page can skip re-protection after an upload. All members run under
// buffer_cache.mutex (OnCPUWrite on guest threads, uploads on draw threads).

#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include "common/logging.h"

namespace VideoCommon {

class VolatilePages {
public:
    static constexpr std::size_t Capacity = 4096;
    static constexpr std::size_t MaxPages = Capacity / 4 * 3; // linear probing stays short at 3/4 load
    static constexpr std::uint32_t PassagesToAdmit = 4;
    static constexpr std::int64_t Window = 500'000'000;      // ns
    static constexpr std::int64_t Lifetime = 1'000'000'000;  // ns: the whole revalidation is this expiry
    static constexpr std::int64_t ReportPeriod = 4'000'000'000;
    static constexpr std::int64_t StaleAfter = 2'000'000'000; // a page with no passage for this long leaves the table
    static constexpr std::int64_t KeepInterval = 16'000'000;

    explicit VolatilePages(bool limit_keeps_) : limit_keeps{limit_keeps_} {}

    [[nodiscard]] static std::int64_t Now() noexcept {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
                   std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    /// One lock passage of OnCPUWrite over `page` (device address >> 12). `gpu_clean` is asked only when the page would
    /// be admitted: true when the GPU never wrote it.
    template <typename GpuClean>
    void NotePassage(std::uint64_t page, std::int64_t now, GpuClean&& gpu_clean) {
        Entry* const entry = Lookup(page, true);
        if (entry == nullptr) {
            ++refused_full; // the table is full: the page is simply not classified
            return;
        }
        if (entry->volatile_since != 0 && !Expire(*entry, now)) {
            return; // still volatile (a texture on the page may keep it trapping): nothing to count
        }
        if (entry->passages == 0 || now - entry->window_start > Window) {
            entry->window_start = now;
            entry->passages = 0;
        }
        entry->last_passage = now;
        if (++entry->passages >= PassagesToAdmit && gpu_clean()) {
            entry->volatile_since = now;
            entry->passages = 0;
            ++volatile_count;
            ++admissions;
        }
    }

    /// Of `candidates` (the pages being uploaded in the 64-page word starting at `first_page`, minus any the GPU wrote),
    /// the ones that stay CPU-modified. `now` is read once per walk, on the first volatile page met (0: not read yet).
    [[nodiscard]] std::uint64_t KeepMask(std::uint64_t first_page, std::uint64_t candidates, std::int64_t& now) {
        std::uint64_t keep = 0;
        for (; candidates != 0 && volatile_count != 0; candidates &= candidates - 1) {
            const int bit = std::countr_zero(candidates);
            Entry* const entry = Lookup(first_page + static_cast<std::uint64_t>(bit), false);
            if (entry == nullptr || entry->volatile_since == 0) {
                continue;
            }
            now = now != 0 ? now : Now();
            if (!Expire(*entry, now)) {
                // The current upload still runs. On a repeat sync, let the normal path clear the dirty bit and re-track
                // the page so the next guest write will be noticed. This limits redundant uploads without delaying one.
                if (limit_keeps) {
                    if (entry->last_kept != 0 && now - entry->last_kept < KeepInterval) {
                        ++reprotected;
                        continue;
                    }
                    entry->last_kept = now;
                }
                keep |= std::uint64_t{1} << bit;
                ++skips;
            }
        }
        return keep;
    }

    /// At most one line every ReportPeriod; also expires what is due and drops the pages that stopped reaching the lock.
    void MaybeReport(std::int64_t now) {
        if (now - last_report < ReportPeriod) {
            return;
        }
        last_report = now;
        // Rebuilt through a member copy: linear probing cannot delete in place, and guest threads run this (not on the
        // stack). The survivors were all in the table, so Lookup always finds them room.
        scratch = entries;
        entries.fill(Entry{});
        used_count = 0;
        for (Entry entry : scratch) {
            if (entry.page_plus_one == 0) {
                continue;
            }
            const bool still_volatile = entry.volatile_since != 0 && !Expire(entry, now);
            if (still_volatile || now - entry.last_passage <= StaleAfter) {
                *Lookup(entry.page_plus_one - 1, true) = entry;
            }
        }
        LOG_INFO(Render_Vulkan,
                 "[VolatilePages] {} pages volatile now; in the last 4 s: {} admitted, {} expired, {} back-to-clean "
                 "transitions skipped, {} re-protected at the interval limit, {} passages on new pages refused "
                 "(table full), {} pages in the table",
                 volatile_count, admissions, expiries, skips, reprotected, refused_full, used_count);
        admissions = expiries = skips = reprotected = refused_full = 0;
    }

    void Clear() {
        entries.fill(Entry{});
        used_count = 0;
        volatile_count = admissions = expiries = skips = reprotected = refused_full = 0;
        last_report = 0;
    }

private:
    struct Entry {
        std::uint64_t page_plus_one = 0; ///< 0: an empty slot
        std::int64_t window_start = 0;
        std::int64_t last_passage = 0;
        std::int64_t volatile_since = 0; ///< 0: not volatile
        std::int64_t last_kept = 0;
        std::uint32_t passages = 0;
    };

    /// True when the entry expired now (it is then an ordinary page again, with no passage counted).
    bool Expire(Entry& entry, std::int64_t now) {
        if (now - entry.volatile_since < Lifetime) {
            return false;
        }
        entry.volatile_since = 0;
        entry.passages = 0;
        --volatile_count;
        ++expiries;
        return true;
    }

    Entry* Lookup(std::uint64_t page, bool insert) {
        static_assert(Capacity == (std::size_t{1} << 12), "the hash keeps 12 bits");
        std::size_t slot = static_cast<std::size_t>((page * 0x9E3779B97F4A7C15ULL) >> (64 - 12));
        for (std::size_t probes = 0; probes < Capacity; ++probes, slot = (slot + 1) & (Capacity - 1)) {
            Entry& entry = entries[slot];
            if (entry.page_plus_one == page + 1) {
                return &entry;
            }
            if (entry.page_plus_one == 0) {
                if (!insert || used_count >= MaxPages) {
                    return nullptr;
                }
                entry.page_plus_one = page + 1;
                ++used_count;
                return &entry;
            }
        }
        return nullptr; // unreachable while MaxPages < Capacity
    }

    std::array<Entry, Capacity> entries{};
    std::array<Entry, Capacity> scratch{};
    std::size_t used_count = 0;
    std::uint64_t volatile_count = 0, admissions = 0, expiries = 0, skips = 0, reprotected = 0, refused_full = 0;
    std::int64_t last_report = 0;
    const bool limit_keeps;
};

/// Null with the key off: the word manager and OnCPUWrite test only this pointer. Set by BeginSessionVolatilePages (the
/// rasterizer's constructor, before any draw), never freed.
inline std::atomic<VolatilePages*> session_volatile_pages{nullptr};

[[nodiscard]] inline VolatilePages* SessionVolatilePages() noexcept {
    return session_volatile_pages.load(std::memory_order_relaxed);
}

inline void BeginSessionVolatilePages() {
    static const char mode = [] {
        const char* const v = std::getenv("EDEN_VOLATILE_PAGES");
        const char selected = v != nullptr ? v[0] : '\0';
        if (selected == '1' || (selected == '2' && v[1] == '\0')) {
            LOG_INFO(Render_Vulkan,
                     "[VolatilePages] EDEN_VOLATILE_PAGES={} (experiment): {} lock passages in {} ms admit a page "
                     "for {} ms; minimum interval between skipping re-protection on the same page: {} ms",
                     selected, VolatilePages::PassagesToAdmit, VolatilePages::Window / 1'000'000,
                     VolatilePages::Lifetime / 1'000'000,
                     selected == '2' ? VolatilePages::KeepInterval / 1'000'000 : 0);
            return selected;
        }
        return '\0';
    }();
    if (VolatilePages* const pages = session_volatile_pages.load(std::memory_order_relaxed)) {
        pages->Clear();
    } else if (mode != '\0') {
        session_volatile_pages.store(new VolatilePages(mode == '2'), std::memory_order_release);
    }
}

} // namespace VideoCommon

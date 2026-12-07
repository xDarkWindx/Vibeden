// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/gpu-produced-data-plan.md 15.13 step 2 (with 15.12 and 15.15): the device pages the GPU has written through the
// buffer cache in this emulation session, one bit per 4 KiB page of the 34-bit device address space (512 KiB). Ported
// in our own form from the Lichii (xDarkWindx/xLichx nx2 87d84d513c67275ad0d6ae50ba51cce76e7e3ded, video_core/nx2.h,
// Nx2MarkGpuWritten and Nx2MayBeGpuWritten; its test src/tests/video_core/gpu_written_pages.cpp is the base of ours).
//
// The bits are sticky for the session: a dispatch that rewrites a page may still be queued on the split's back when the
// front reads a command list from it, so a bit is never cleared while a session runs. They are a filter for the front
// (an entry with no bit set is read as before), not the exact set of GPU data: the buffer cache keeps that
// (gpu_modified_ranges) and the provenance of the words (15.15). False positives are expected and harmless.
//
// One writer, the back (the buffer cache), with relaxed atomics; the front reads them without a lock after the wait of
// the cut (15.13 step 1), which orders what the back marked before it. The session's two sets are parts of the page
// ledger (video_core/page_ledger.h, critical-path-study.md 10.140 U1), cleared when the session lifecycle resets, with no
// back thread.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace VideoCommon {

class GpuWrittenPages {
public:
    static constexpr std::uint64_t PageBits = 12;
    static constexpr std::uint64_t PageSize = std::uint64_t{1} << PageBits;
    /// The device address space (host1x/gpu_device_memory_manager.h, device_virtual_bits).
    static constexpr std::uint64_t AddressBits = 34;
    static constexpr std::uint64_t Pages = std::uint64_t{1} << (AddressBits - PageBits);
    static constexpr std::size_t Words = static_cast<std::size_t>(Pages / 64);
    static constexpr std::size_t SummaryWords = Words / 64;
    static constexpr std::size_t SuperSummaryWords = SummaryWords / 64;

    /// Marks every page [address, address + size) touches. Past the address space: the pages up to its end. Returns
    /// the words of the bitmap read (15.9 item 1, statistics). `order` is the order of the read-modify-write that sets a
    /// missing bit (a word whose bits are all set already is not written).
    std::uint64_t Mark(std::uint64_t address, std::uint64_t size,
                       std::memory_order order = std::memory_order_relaxed) {
        if (size == 0) {
            return 0;
        }
        const std::uint64_t first = address >> PageBits;
        if (first >= Pages) {
            return 0;
        }
        std::uint64_t read = 0;
        const std::uint64_t end = address + size - 1;
        // An end that wraps around the 64-bit range marks up to the end of the space.
        const std::uint64_t last = end < address ? Pages - 1 : (std::min)(end >> PageBits, Pages - 1);
        // A word at a time, skipping already-full 256 KiB words and 16 MiB superblocks via L1-resident summaries.
        for (std::uint64_t page = first; page <= last;) {
            const std::uint64_t first_bit = page & 63;
            const std::size_t word_idx = static_cast<std::size_t>(page >> 6);
            if (first_bit == 0) {
                const std::uint64_t remaining = last - page + 1;
                if (remaining >= 4096 && (word_idx & 63) == 0) {
                    const std::size_t sum_idx = word_idx >> 6;
                    if (((super_summary[sum_idx >> 6] >> (sum_idx & 63)) & 1) != 0) {
                        read += 64;
                        page += 4096;
                        continue;
                    }
                }
                if (remaining >= 64) {
                    if (((summary[word_idx >> 6] >> (word_idx & 63)) & 1) != 0) {
                        ++read;
                        page += 64;
                        continue;
                    }
                }
            } else if (((summary[word_idx >> 6] >> (word_idx & 63)) & 1) != 0) {
                const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);
                ++read;
                page += bits;
                continue;
            }
            const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);
            const std::uint64_t mask = (bits == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1) << first_bit;
            auto& word = words[word_idx];
            std::uint64_t cur = word.load(std::memory_order_relaxed);
            if ((cur & mask) != mask) {
                cur = word.fetch_or(mask, order) | mask;
            }
            if (cur == ~std::uint64_t{0}) {
                SetSummaryFull(word_idx);
            }
            ++read;
            page += bits;
        }
        return read;
    }

    /// Whether the page of `address` is marked. Past the address space: false (no device page there).
    [[nodiscard]] bool Test(std::uint64_t address) const {
        const std::uint64_t page = address >> PageBits;
        if (page >= Pages) {
            return false;
        }
        return ((words[static_cast<std::size_t>(page / 64)].load(std::memory_order_relaxed) >> (page % 64)) & 1) != 0;
    }

    /// False only when no page of [address, address + size) is marked. A range that leaves the address space (or
    /// wraps) answers true: the caller cannot rule it out.
    [[nodiscard]] bool Any(std::uint64_t address, std::uint64_t size,
                           std::memory_order order = std::memory_order_relaxed) const {
        if (size == 0) {
            return false;
        }
        const std::uint64_t first = address >> PageBits;
        const std::uint64_t end = address + size - 1;
        if (end < address) {
            return true;
        }
        const std::uint64_t last = end >> PageBits;
        if (last >= Pages) {
            return true;
        }
        for (std::uint64_t page = first; page <= last; ++page) {
            if (((words[static_cast<std::size_t>(page / 64)].load(order) >> (page % 64)) & 1) != 0) {
                return true;
            }
        }
        return false;
    }

    /// True only when EVERY page [address, address + size) touches is marked. An empty range, a range that leaves the
    /// address space and a range that wraps answer false: the caller cannot assert anything there. The counterpart of
    /// Any for a reader that needs all pages (docs/draw-path-plan.md 11, the held-write mirror).
    [[nodiscard]] bool All(std::uint64_t address, std::uint64_t size) const {
        if (size == 0) {
            return false;
        }
        const std::uint64_t first = address >> PageBits;
        const std::uint64_t end = address + size - 1;
        if (end < address) {
            return false;
        }
        const std::uint64_t last = end >> PageBits;
        if (last >= Pages) {
            return false;
        }
        std::uint64_t page = first;
        while (page <= last) {
            const std::uint64_t first_bit = page % 64;
            const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);
            const std::uint64_t mask = RunMask(first_bit, bits);
            if ((words[static_cast<std::size_t>(page / 64)].load(std::memory_order_relaxed) & mask) != mask) {
                return false;
            }
            page += bits;
        }
        return true;
    }

    /// Any, with a read-modify-write (fetch_or of zero, acq_rel) on every word it reads instead of a load: each read is
    /// the last value of the word in its modification order, and it releases what this thread stored before it. For a
    /// reader that pairs with a writer's acq_rel Mark of the same word (the held-write mirror's guest recheck,
    /// docs/gpu-produced-data-plan.md 15.68, LW-B1). A range that leaves the address space (or wraps) answers true.
    [[nodiscard]] bool AnySynchronized(std::uint64_t address, std::uint64_t size) {
        if (size == 0) {
            return false;
        }
        const std::uint64_t first = address >> PageBits;
        const std::uint64_t end = address + size - 1;
        if (end < address) {
            return true;
        }
        const std::uint64_t last = end >> PageBits;
        if (last >= Pages) {
            return true;
        }
        for (std::uint64_t page = first; page <= last;) {
            const std::uint64_t first_bit = page % 64;
            const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);
            const std::uint64_t mask = RunMask(first_bit, bits);
            if ((words[static_cast<std::size_t>(page / 64)].fetch_or(0, std::memory_order_acq_rel) & mask) != 0) {
                return true;
            }
            page += bits;
        }
        return false;
    }

    /// Clears every page [address, address + size) touches (the inverse of Mark, same rounding and same limits). The
    /// session sets above never use it; the held-write mirror (docs/draw-path-plan.md 11) does. Same single writer as
    /// Mark. Returns the words of the bitmap visited.
    std::uint64_t Unmark(std::uint64_t address, std::uint64_t size) {
        if (size == 0) {
            return 0;
        }
        const std::uint64_t first = address >> PageBits;
        if (first >= Pages) {
            return 0;
        }
        std::uint64_t read = 0;
        const std::uint64_t end = address + size - 1;
        const std::uint64_t last = (std::min)(end < address ? ~std::uint64_t{0} : end >> PageBits, Pages - 1);
        std::uint64_t page = first;
        while (page <= last) {
            const std::uint64_t first_bit = page % 64;
            const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);
            const std::uint64_t mask = RunMask(first_bit, bits);
            const std::size_t word_idx = static_cast<std::size_t>(page / 64);
            auto& word = words[word_idx];
            if ((word.load(std::memory_order_relaxed) & mask) != 0) {
                word.fetch_and(~mask, std::memory_order_relaxed);
                ClearSummaryFull(word_idx);
            }
            read += 1;
            page += bits;
        }
        return read;
    }

    /// Word-level forms for a writer that already knows the word and the pages (the tracker's words are 64 pages and
    /// aligned like these). `index` past the bitmap is ignored.
    void MarkWord(std::size_t index, std::uint64_t mask) {
        if (index < Words && mask != 0) {
            const std::uint64_t after = words[index].fetch_or(mask, std::memory_order_relaxed) | mask;
            if (after == ~std::uint64_t{0}) {
                SetSummaryFull(index);
            }
        }
    }
    void UnmarkWord(std::size_t index, std::uint64_t mask) {
        if (index < Words && mask != 0) {
            words[index].fetch_and(~mask, std::memory_order_relaxed);
            ClearSummaryFull(index);
        }
    }

    /// A new emulation session: no page written yet. Only with no writer running.
    void Clear() {
        for (auto& word : words) {
            word.store(0, std::memory_order_relaxed);
        }
        summary.fill(0);
        super_summary.fill(0);
    }

    /// The raw word, for tests.
    [[nodiscard]] std::uint64_t Word(std::size_t index) const {
        return words[index].load(std::memory_order_relaxed);
    }

private:
    /// `bits` pages from `first_bit` inside one word.
    static constexpr std::uint64_t RunMask(std::uint64_t first_bit, std::uint64_t bits) {
        return (~std::uint64_t{0} >> (64 - bits)) << first_bit; // bits is 1..64
    }

    void SetSummaryFull(std::size_t word_idx) noexcept {
        const std::size_t sum_idx = word_idx >> 6;
        const std::uint64_t next = summary[sum_idx] | (std::uint64_t{1} << (word_idx & 63));
        summary[sum_idx] = next;
        if (next == ~std::uint64_t{0}) {
            super_summary[sum_idx >> 6] |= std::uint64_t{1} << (sum_idx & 63);
        }
    }

    void ClearSummaryFull(std::size_t word_idx) noexcept {
        const std::size_t sum_idx = word_idx >> 6;
        summary[sum_idx] &= ~(std::uint64_t{1} << (word_idx & 63));
        super_summary[sum_idx >> 6] &= ~(std::uint64_t{1} << (sum_idx & 63));
    }

    std::array<std::atomic<std::uint64_t>, Words> words{};
    // Writer-private exact all-1s summaries (8 KiB + 128 B): a set bit guarantees every underlying page bit is 1.
    std::array<std::uint64_t, SummaryWords> summary{};
    std::array<std::uint64_t, SuperSummaryWords> super_summary{};
};

/// 15.9 item 1 and 15.13 step 2: the ranges (address, size) a sticky, idempotent set (the bits above, the provenance of
/// 15.15) already took, so the back does not apply the same range again: the cost follows the distinct ranges, not the
/// bindings. Direct-mapped: a collision only forgets a range, which is then applied again (idempotent, so still
/// correct). Never used to skip a non-idempotent effect (15.13 step 2). One owner (the back); Clear with the set.
template <std::size_t Slots>
class RangeMemo {
    static_assert(Slots != 0 && (Slots & (Slots - 1)) == 0, "Slots must be a power of two");

public:
    /// True when (address, size) was already taken; otherwise remembers it and answers false.
    bool Seen(std::uint64_t address, std::uint64_t size) {
        // Zero is the empty slot: a range of size zero is never stored (nothing to apply).
        if (size == 0) {
            return true;
        }
        Slot& slot = table[Index(address, size)];
        if (slot.address == address && slot.size == size) {
            return true;
        }
        slot.address = address;
        slot.size = size;
        return false;
    }

    void Clear() {
        table.fill(Slot{});
    }

private:
    struct Slot {
        std::uint64_t address{};
        std::uint64_t size{};
    };

    static std::size_t Index(std::uint64_t address, std::uint64_t size) {
        std::uint64_t key = address ^ (size * 0x9E3779B97F4A7C15ULL);
        key ^= key >> 29;
        key *= 0xBF58476D1CE4E5B9ULL;
        key ^= key >> 32;
        return static_cast<std::size_t>(key & (Slots - 1));
    }

    std::array<Slot, Slots> table{};
};

} // namespace VideoCommon

// The session sets (SessionGpuWrittenPages, SessionGpuReachPages) belong to the page ledger, which needs GpuWrittenPages
// complete: included at the end, so every file that reads them through this header keeps finding them here.
#include "video_core/page_ledger.h"

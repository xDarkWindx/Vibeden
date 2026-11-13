// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include "common/range_sets.h"

// CQ4 (docs/perf-ledger.md 9.1, 9.2 and 9.3): a Common::RangeSet with one bit per page in front of it.
//
// The buffer cache asks its set of GPU-modified ranges hundreds of thousands of times a second whether a span
// intersects it, nearly always inside one page and nearly always to hear "no". The exact set answers with a tree
// lookup; here a bit per page answers "no" for every page no range touches, and only a set bit goes to the tree.
//
// Invariant: the bit of a page inside the map is set exactly when some range of the set touches that page. Add sets
// the pages of the range; Subtract clears the pages the removed span covers whole (nothing can be left in them) and
// asks the tree again only for the at most two pages at its ends that it covers in part and whose bit is set, so its
// cost does not grow with the span (Perf-D5); Clear zeroes the map. A query that reaches past the map goes to the tree:
// the answer stays exact for any address, the map only makes it cheaper.
//
// Not thread-safe: owned and used under the owner's lock, like the RangeSet it wraps. Pure on purpose (the map is a
// std::vector of words): tools/cq-harness builds it with the real range_sets.inc.
namespace Common {

template <typename AddressType, std::size_t AddressBits, std::size_t PageBits = 12>
class PageFilteredRangeSet {
    static_assert(AddressBits > PageBits && AddressBits <= 48, "the map covers [0, 2^AddressBits)");

public:
    static constexpr std::size_t PageSize = std::size_t{1} << PageBits;
    static constexpr std::uint64_t MapPages = std::uint64_t{1} << (AddressBits - PageBits);
    static constexpr std::size_t MapWords = static_cast<std::size_t>((MapPages + 63) / 64);
    static constexpr std::size_t MapBytes = MapWords * sizeof(std::uint64_t);
    static_assert(MapBytes <= (std::size_t{1} << 20), "the page map has a 1 MiB ceiling (docs/perf-ledger.md 9.2)");

    PageFilteredRangeSet() = default;
    PageFilteredRangeSet(const PageFilteredRangeSet&) = delete;
    PageFilteredRangeSet& operator=(const PageFilteredRangeSet&) = delete;

    void Add(AddressType base_address, std::size_t size) {
        exact.Add(base_address, size);
        if (size == 0) {
            return;
        }
        if (words.empty()) {
            words.assign(MapWords, 0); // allocated on the first range
        }
        const Span span = PagesOf(base_address, size);
        SetBits(span.first, span.last_in_map);
    }

    void Subtract(AddressType base_address, std::size_t size) {
        exact.Subtract(base_address, size);
        if (size == 0 || words.empty()) {
            return;
        }
        const Span span = PagesOf(base_address, size);
        if (span.first >= MapPages) {
            return;
        }
        const std::uint64_t start = static_cast<std::uint64_t>(base_address);
        const std::uint64_t end = span.end; // saturated at the top of the address type
        // The pages covered whole hold nothing of the set any more; the ends covered in part may.
        const std::uint64_t first_whole = (start % PageSize) == 0 ? span.first : span.first + 1;
        const std::uint64_t past_whole = end / PageSize; // pages below this one end at or before `end`
        const std::uint64_t last = span.last_in_map;
        if (first_whole < past_whole && first_whole <= last) {
            ClearBits(first_whole, std::min<std::uint64_t>(past_whole - 1, last));
        }
        Recompute(span.first);
        if (last != span.first) {
            Recompute(last);
        }
    }

    void Clear() {
        exact.Clear();
        std::fill(words.begin(), words.end(), 0);
    }

    [[nodiscard]] bool Empty() const {
        return exact.Empty();
    }

    /// Whether any range overlaps [base_address, base_address + size).
    [[nodiscard]] bool Intersects(AddressType base_address, std::size_t size) const {
        bool by_map = false;
        return Intersects(base_address, size, by_map);
    }

    /// The same; by_map says whether the page map gave the answer without the tree (always a "no").
    [[nodiscard]] bool Intersects(AddressType base_address, std::size_t size, bool& by_map) const {
        by_map = false;
        if (size == 0) {
            return false; // as RangeSet::Intersects
        }
        if (words.empty()) {
            by_map = true; // nothing was ever added
            return false;
        }
        const Span span = PagesOf(base_address, size);
        if (span.past_map) {
            return exact.Intersects(base_address, size);
        }
        if (!AnyBit(span.first, span.last_in_map)) {
            by_map = true;
            return false;
        }
        return exact.Intersects(base_address, size);
    }

    template <typename Func>
    void ForEach(Func&& func) const {
        exact.ForEach(std::forward<Func>(func));
    }

    template <typename Func>
    void ForEachInRange(AddressType base_address, std::size_t size, Func&& func) const {
        exact.ForEachInRange(base_address, size, std::forward<Func>(func));
    }

    /// The exact set, for readers that take a RangeSet (the EDEN_LIST_DIAG hook).
    [[nodiscard]] const RangeSet<AddressType>& Exact() const {
        return exact;
    }

    /// Whether the map marks the page (tests and the invariant check); false for a page past the map.
    [[nodiscard]] bool PageMarked(std::uint64_t page) const {
        return !words.empty() && page < MapPages && ((words[page / 64] >> (page % 64)) & 1) != 0;
    }

    /// Tree lookups Subtract made to recompute the pages at its ends, since construction (tests; not hot).
    [[nodiscard]] std::uint64_t RecomputeLookups() const {
        return recompute_lookups;
    }

private:
    struct Span {
        std::uint64_t first;       ///< First page touched
        std::uint64_t last_in_map; ///< Last page touched, clamped to the last page of the map
        std::uint64_t end;         ///< One past the last byte, saturated at the top of the address type
        bool past_map;             ///< Some byte lies at or past the top of the map
    };

    static Span PagesOf(AddressType base_address, std::size_t size) {
        const std::uint64_t start = static_cast<std::uint64_t>(base_address);
        const std::uint64_t room = std::numeric_limits<std::uint64_t>::max() - start;
        const std::uint64_t end = static_cast<std::uint64_t>(size) > room ? std::numeric_limits<std::uint64_t>::max()
                                                                          : start + size;
        const std::uint64_t first = start / PageSize;
        const std::uint64_t last = (end - 1) / PageSize;
        return Span{first, std::min<std::uint64_t>(last, MapPages - 1), end, last >= MapPages};
    }

    static std::uint64_t MaskOf(std::uint64_t from_bit, std::uint64_t to_bit) {
        // Bits from_bit..to_bit (inclusive) of one word.
        const std::uint64_t high = to_bit == 63 ? ~std::uint64_t{0} : ((std::uint64_t{1} << (to_bit + 1)) - 1);
        return high & ~((std::uint64_t{1} << from_bit) - 1);
    }

    template <typename WordOp>
    void ForWords(std::uint64_t first, std::uint64_t last, WordOp&& op) {
        if (first > last) {
            return;
        }
        const std::uint64_t first_word = first / 64;
        const std::uint64_t last_word = last / 64;
        for (std::uint64_t w = first_word; w <= last_word; ++w) {
            const std::uint64_t from = w == first_word ? first % 64 : 0;
            const std::uint64_t to = w == last_word ? last % 64 : 63;
            op(words[w], MaskOf(from, to));
        }
    }

    void SetBits(std::uint64_t first, std::uint64_t last) {
        ForWords(first, last, [](std::uint64_t& word, std::uint64_t mask) { word |= mask; });
    }

    void ClearBits(std::uint64_t first, std::uint64_t last) {
        ForWords(first, last, [](std::uint64_t& word, std::uint64_t mask) { word &= ~mask; });
    }

    [[nodiscard]] bool AnyBit(std::uint64_t first, std::uint64_t last) const {
        const std::uint64_t first_word = first / 64;
        const std::uint64_t last_word = last / 64;
        for (std::uint64_t w = first_word; w <= last_word; ++w) {
            const std::uint64_t from = w == first_word ? first % 64 : 0;
            const std::uint64_t to = w == last_word ? last % 64 : 63;
            if ((words[w] & MaskOf(from, to)) != 0) {
                return true;
            }
        }
        return false;
    }

    /// Asks the tree again for one page whose bit is set (an end of a subtracted span).
    void Recompute(std::uint64_t page) {
        if (!PageMarked(page)) {
            return;
        }
        ++recompute_lookups;
        const AddressType page_address = static_cast<AddressType>(page * PageSize);
        if (!exact.Intersects(page_address, PageSize)) {
            words[page / 64] &= ~(std::uint64_t{1} << (page % 64));
        }
    }

    RangeSet<AddressType> exact;
    std::vector<std::uint64_t> words; ///< Empty until the first Add; MapWords words after
    std::uint64_t recompute_lookups = 0;
};

} // namespace Common

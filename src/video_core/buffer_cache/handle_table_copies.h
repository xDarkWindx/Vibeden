// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/critical-path-study.md 10.144 (HT1): the decision "is the copy of this table of texture handles current?", over
// the page copies of list_page_copies.h read by the HandleTable reader. Pure: no buffer cache, no Vulkan; it reads the
// table's verdicts and never bytes. Nobody consumes it for a draw yet (HT3); the lent draw asks it for its statistics, to
// say how often a draw could have been posted and why not.
//
// A range is current only when every page of it is registered for the reader and its copy is the page's content for the
// words the range reads. One page that is not makes the range not current: the draw stays lent, as today. Threads: as
// the table (E, under the buffer cache's mutex).

#include <cstddef>
#include <cstdint>

#include "video_core/buffer_cache/list_page_copies.h"

namespace VideoCommon::HandleTableCopies {

namespace C = ::VideoCommon::ListPageCopies;

/// What the check of a range found. Partial: part of the range is covered by a current copy (some pages current and
/// others not, or a copy that holds only some of the words of its page). The other reasons are those of a range with no
/// current page: Unregistered (never seen as a table), NoCopy (registered, but no producer's copy of it exists: a
/// producer without a copy, or no producer), Stale (a mutation since the producer's copy).
enum class Verdict : std::uint8_t { Current, Partial, Unregistered, NoCopy, Stale };
inline constexpr std::size_t NumVerdicts = 5;

[[nodiscard]] constexpr const char* VerdictName(Verdict verdict) noexcept {
    switch (verdict) {
    case Verdict::Current:
        return "current";
    case Verdict::Partial:
        return "covered in part";
    case Verdict::Unregistered:
        return "not registered";
    case Verdict::NoCopy:
        return "registered, no copy";
    case Verdict::Stale:
        return "changed since the copy";
    }
    return "?";
}

/// The words of page `page` that [address, address + size) touches, a partly touched word counted whole (the copy is
/// read by words). Empty when the range does not meet the page.
[[nodiscard]] inline C::WordSet WordsOnPage(std::uint64_t address, std::uint64_t size, std::uint64_t page) noexcept {
    C::WordSet words;
    if (size == 0) {
        return words;
    }
    const std::uint64_t page_begin = page * C::PageSize;
    const std::uint64_t page_end = page_begin + C::PageSize;
    const std::uint64_t begin = address > page_begin ? address : page_begin;
    const std::uint64_t end = address + size < page_end ? address + size : page_end;
    if (begin >= end) {
        return words;
    }
    for (std::uint64_t word = (begin - page_begin) / 4; word < (end - page_begin + 3) / 4; ++word) {
        words.set(static_cast<std::size_t>(word));
    }
    return words;
}

/// The verdicts of the pages of one range, folded into the range's.
class RangeTally {
public:
    constexpr void Add(C::Verdict page) noexcept {
        ++pages;
        switch (page) {
        case C::Verdict::Hit:
            ++hit;
            break;
        case C::Verdict::FallbackIncomplete:
            ++incomplete;
            break;
        case C::Verdict::FallbackUnregistered:
            ++unregistered;
            break;
        case C::Verdict::FallbackNew:
            ++no_copy;
            break;
        case C::Verdict::FallbackStale:
            ++stale;
            break;
        }
    }

    /// An empty range reads nothing, and nothing says it is current: Unregistered.
    [[nodiscard]] constexpr Verdict Result() const noexcept {
        if (pages == 0) {
            return Verdict::Unregistered;
        }
        if (hit == pages) {
            return Verdict::Current;
        }
        if (hit != 0 || incomplete != 0) {
            return Verdict::Partial;
        }
        if (unregistered != 0) {
            return Verdict::Unregistered;
        }
        return no_copy != 0 ? Verdict::NoCopy : Verdict::Stale;
    }

private:
    std::uint64_t pages{};
    std::uint64_t hit{};
    std::uint64_t incomplete{};
    std::uint64_t unregistered{};
    std::uint64_t no_copy{};
    std::uint64_t stale{};
};

/// Whether the copies of `table` are the content of the bytes [address, address + size) for the handle table reader.
template <class Table>
[[nodiscard]] Verdict CheckRange(const Table& table, std::uint64_t address, std::uint64_t size) {
    RangeTally tally;
    if (size != 0) {
        const std::uint64_t first = address / C::PageSize;
        const std::uint64_t last = (address + size - 1) / C::PageSize;
        for (std::uint64_t page = first; page <= last; ++page) {
            tally.Add(table.CanUseCopy(page, WordsOnPage(address, size, page), C::Reader::HandleTable));
        }
    }
    return tally.Result();
}

} // namespace VideoCommon::HandleTableCopies

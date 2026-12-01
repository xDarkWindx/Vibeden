// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/critical-path-study.md 10.144 (HT1, HT2): the decision "is the copy of this table of texture handles current?",
// over the page copies of list_page_copies.h read by the HandleTable reader, and the comparison of a lent draw's table,
// as the download brought it, with those copies (the `verify` mode of the handle_table_read policy). Pure: no buffer
// cache, no Vulkan; CheckRange reads the table's verdicts and never bytes, CompareRange reads the bytes through the
// caller's two functions. Nobody serves a draw from a copy yet (HT3); the lent draw asks CheckRange for its statistics,
// to say how often a draw could have been posted and why not, and `verify` asks CompareRange whether the copy it could
// have posted from holds the bytes the download brought.
//
// A range is current only when every page of it is registered for the reader and its copy is the page's content for the
// words the range reads. One page that is not makes the range not current: the draw stays lent, as today, and `verify`
// compares nothing for it. Threads: as the table (under the buffer cache's mutex).

#include <algorithm>
#include <array>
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

/// What the comparison of a range with its copies found (docs/critical-path-study.md 10.144 HT2). Agree and Disagree are
/// the compared ones. Partial, Unregistered, NoCopy and Stale are CheckRange's reasons (Verdict) for a range that is not
/// current: not compared. Unreadable: the range is current but the bytes of a copy cannot be read yet (the caller's
/// copy_page answered nullptr: the copy's tick is not known done), so nothing from that page on was compared; nobody
/// waits for it.
enum class Outcome : std::uint8_t { Agree, Disagree, Partial, Unregistered, NoCopy, Stale, Unreadable };
inline constexpr std::size_t NumOutcomes = 7;

[[nodiscard]] constexpr const char* OutcomeName(Outcome outcome) noexcept {
    switch (outcome) {
    case Outcome::Agree:
        return "agree";
    case Outcome::Disagree:
        return "disagree";
    case Outcome::Partial:
        return "covered in part";
    case Outcome::Unregistered:
        return "not registered";
    case Outcome::NoCopy:
        return "registered, no copy";
    case Outcome::Stale:
        return "changed since the copy";
    case Outcome::Unreadable:
        return "copy tick not done";
    }
    return "?";
}

/// The outcome of a range that CheckRange did not find current (Current itself is not a reason: it asks for the bytes).
[[nodiscard]] constexpr Outcome NotComparedOutcome(Verdict verdict) noexcept {
    switch (verdict) {
    case Verdict::Partial:
        return Outcome::Partial;
    case Verdict::Unregistered:
        return Outcome::Unregistered;
    case Verdict::NoCopy:
        return Outcome::NoCopy;
    case Verdict::Stale:
    case Verdict::Current:
        break;
    }
    return Outcome::Stale;
}

struct Comparison {
    Outcome outcome{Outcome::Unregistered};
    /// The bytes compared that were equal: all the range's for Agree, those before the first difference for Disagree,
    /// those of the pages before the unreadable one for Unreadable.
    std::uint64_t bytes{};
    /// Disagree only: the address of the first byte that differs.
    std::uint64_t first_difference{};
};

/// Compares the bytes [address, address + size) the download brought with the copies of the pages of the range, when
/// CheckRange finds the range current. `copy_page(page)` answers the pointer to the 4 KiB of that page's copy, or nullptr
/// when they cannot be read now; `read_guest(address, destination, length)` reads the guest's bytes the draw reads (the
/// ones the download wrote). Only the bytes of the range are compared (a copy holds the whole page), page after page; the
/// first difference ends it.
template <class Table, class CopyPage, class ReadGuest>
[[nodiscard]] Comparison CompareRange(const Table& table, std::uint64_t address, std::uint64_t size, CopyPage&& copy_page,
                                      ReadGuest&& read_guest) {
    const Verdict verdict = CheckRange(table, address, size);
    if (verdict != Verdict::Current) {
        return {NotComparedOutcome(verdict), 0, 0};
    }
    Comparison result{Outcome::Agree, 0, 0};
    std::array<std::uint8_t, C::PageSize> guest;
    const std::uint64_t first = address / C::PageSize;
    const std::uint64_t last = (address + size - 1) / C::PageSize;
    for (std::uint64_t page = first; page <= last; ++page) {
        const std::uint8_t* const copy = copy_page(page);
        if (copy == nullptr) {
            result.outcome = Outcome::Unreadable;
            return result;
        }
        const std::uint64_t page_begin = page * C::PageSize;
        const std::uint64_t begin = (std::max)(address, page_begin);
        const std::uint64_t end = (std::min)(address + size, page_begin + C::PageSize);
        const std::uint64_t length = end - begin;
        read_guest(begin, guest.data(), length);
        const std::uint8_t* const theirs = copy + (begin - page_begin);
        const auto guest_end = guest.begin() + static_cast<std::ptrdiff_t>(length);
        const auto differ = std::mismatch(guest.begin(), guest_end, theirs);
        if (differ.first != guest_end) {
            const auto offset = static_cast<std::uint64_t>(differ.first - guest.begin());
            return {Outcome::Disagree, result.bytes + offset, begin + offset};
        }
        result.bytes += length;
    }
    return result;
}

/// The counters a comparison feeds (docs/critical-path-study.md 10.144 HT2), in this order: ranges compared, those that
/// disagree (must stay 0), bytes compared, then the ranges not compared, by reason.
enum class Counter : std::uint8_t { Compared, Disagree, Bytes, Partial, Unregistered, NoCopy, Stale, Unreadable };
inline constexpr std::size_t NumCounters = 8;

/// Tells `add(counter, amount)` what one comparison counts for.
template <class Add>
void Count(const Comparison& comparison, Add&& add) {
    switch (comparison.outcome) {
    case Outcome::Agree:
        add(Counter::Compared, 1);
        add(Counter::Bytes, comparison.bytes);
        break;
    case Outcome::Disagree:
        add(Counter::Compared, 1);
        add(Counter::Disagree, 1);
        add(Counter::Bytes, comparison.bytes);
        break;
    case Outcome::Partial:
        add(Counter::Partial, 1);
        break;
    case Outcome::Unregistered:
        add(Counter::Unregistered, 1);
        break;
    case Outcome::NoCopy:
        add(Counter::NoCopy, 1);
        break;
    case Outcome::Stale:
        add(Counter::Stale, 1);
        break;
    case Outcome::Unreadable:
        add(Counter::Unreadable, 1);
        add(Counter::Bytes, comparison.bytes);
        break;
    }
}

} // namespace VideoCommon::HandleTableCopies

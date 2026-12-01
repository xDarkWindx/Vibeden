// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.144 (HT1, HT2), against the real video_core/buffer_cache/handle_table_copies.h over the real
// list_page_copies.h table: the words a range reads on a page, the fold of the page verdicts into the range's, and the
// check of a range with the handle table reader (a copy older than its mutation, a page nobody registered, a copy
// recorded before the producer's last write, a range covered in part).

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/buffer_cache/handle_table_copies.h"
#include "video_core/buffer_cache/list_page_copies.h"

namespace {
namespace C = VideoCommon::ListPageCopies;
namespace H = VideoCommon::HandleTableCopies;
using Kind = C::MutationKind;
using Table = C::Table<int>;

constexpr std::uint64_t Base = 0x40000; // page 0x40

/// Registers [address, address + size) for the handle table.
void Register(Table& table, std::uint64_t address, std::uint64_t size) {
    table.Register(address, size, C::Reader::HandleTable, 1024, [](std::uint64_t) {});
}

/// A producer wrote [address, + size) and the copies of the pages it wrote were recorded at `tick`.
void Produce(Table& table, std::uint64_t address, std::uint64_t size, std::uint64_t tick, bool complete = true,
             C::WordSet covered = C::WordSet{}.set()) {
    table.NoteMutation(address, size, Kind::ProducerCopy, C::Reader::HandleTable);
    for (const std::uint64_t page : table.TakePending()) {
        REQUIRE(table.RecordCopy(page, tick, covered, complete, static_cast<int>(page)));
    }
}
} // namespace

TEST_CASE("handle table copies: the words a range reads on a page, a touched word whole", "[handle-table-copies]") {
    const auto words = H::WordsOnPage(Base + 6, 4, Base / C::PageSize); // bytes 6..9: words 1 and 2
    CHECK(words.count() == 2);
    CHECK(words.test(1));
    CHECK(words.test(2));
    // A range that runs past the page takes the page's end, and the next page its start.
    const auto first = H::WordsOnPage(Base + C::PageSize - 8, 16, Base / C::PageSize);
    CHECK(first.count() == 2);
    CHECK(first.test(C::WordsPerPage - 1));
    const auto second = H::WordsOnPage(Base + C::PageSize - 8, 16, Base / C::PageSize + 1);
    CHECK(second.count() == 2);
    CHECK(second.test(0));
    CHECK(second.test(1));
    CHECK(H::WordsOnPage(Base, 16, Base / C::PageSize + 1).none()); // another page
    CHECK(H::WordsOnPage(Base, 0, Base / C::PageSize).none());
}

TEST_CASE("handle table copies: the page verdicts fold into the range's", "[handle-table-copies]") {
    using V = C::Verdict;
    const auto fold = [](std::initializer_list<V> verdicts) {
        H::RangeTally tally;
        for (const V verdict : verdicts) {
            tally.Add(verdict);
        }
        return tally.Result();
    };
    CHECK(fold({}) == H::Verdict::Unregistered); // a range with no page says nothing
    CHECK(fold({V::Hit}) == H::Verdict::Current);
    CHECK(fold({V::Hit, V::Hit, V::Hit}) == H::Verdict::Current);
    CHECK(fold({V::Hit, V::FallbackStale}) == H::Verdict::Partial);
    CHECK(fold({V::FallbackNew, V::Hit}) == H::Verdict::Partial);
    CHECK(fold({V::FallbackUnregistered, V::Hit, V::Hit}) == H::Verdict::Partial);
    CHECK(fold({V::FallbackIncomplete}) == H::Verdict::Partial); // the copy holds only some words of its page
    CHECK(fold({V::FallbackIncomplete, V::FallbackStale}) == H::Verdict::Partial);
    CHECK(fold({V::FallbackUnregistered}) == H::Verdict::Unregistered);
    CHECK(fold({V::FallbackStale, V::FallbackUnregistered}) == H::Verdict::Unregistered);
    CHECK(fold({V::FallbackNew, V::FallbackUnregistered}) == H::Verdict::Unregistered);
    CHECK(fold({V::FallbackNew, V::FallbackStale}) == H::Verdict::NoCopy);
    CHECK(fold({V::FallbackNew}) == H::Verdict::NoCopy);
    CHECK(fold({V::FallbackStale}) == H::Verdict::Stale);
    CHECK(fold({V::FallbackStale, V::FallbackStale}) == H::Verdict::Stale);
}

TEST_CASE("handle table copies: a range is current only when every page of it is", "[handle-table-copies]") {
    Table table;
    const std::uint64_t size = 3 * C::PageSize;
    CHECK(H::CheckRange(table, Base, size) == H::Verdict::Unregistered); // nothing registered
    Register(table, Base, size);
    CHECK(H::CheckRange(table, Base, size) == H::Verdict::NoCopy); // registered, no producer's copy
    Produce(table, Base, size, 10);
    CHECK(H::CheckRange(table, Base, size) == H::Verdict::Current);
    CHECK(H::CheckRange(table, Base + 100, 40) == H::Verdict::Current); // a part of one page
    // The check never takes the pages past the range: one byte past the end is another page.
    CHECK(H::CheckRange(table, Base + size, 1) == H::Verdict::Unregistered);
    CHECK(H::CheckRange(table, Base, size + 1) == H::Verdict::Partial);
    CHECK(H::CheckRange(table, Base, 0) == H::Verdict::Unregistered);
}

TEST_CASE("handle table copies: a copy with a mutation after it is not current", "[handle-table-copies]") {
    for (const Kind kind : {Kind::Draw, Kind::Inline, Kind::Clear, Kind::Upload, Kind::Delete}) {
        INFO(static_cast<int>(kind));
        Table table;
        Register(table, Base, 2 * C::PageSize);
        Produce(table, Base, 2 * C::PageSize, 10);
        REQUIRE(H::CheckRange(table, Base, 2 * C::PageSize) == H::Verdict::Current);
        table.NoteMutation(Base + C::PageSize + 8, 4, kind, C::Reader::HandleTable); // the second page
        CHECK(H::CheckRange(table, Base, 2 * C::PageSize) == H::Verdict::Partial);
        CHECK(H::CheckRange(table, Base + C::PageSize, C::PageSize) == H::Verdict::Stale);
        CHECK(H::CheckRange(table, Base, C::PageSize) == H::Verdict::Current); // the first page still is
        Produce(table, Base + C::PageSize, 4, 20);
        CHECK(H::CheckRange(table, Base, 2 * C::PageSize) == H::Verdict::Current);
    }
}

TEST_CASE("handle table copies: a copy recorded before the producer's last write is not current", "[handle-table-copies]") {
    Table table;
    Register(table, Base, C::PageSize);
    Produce(table, Base, 64, 10);
    REQUIRE(H::CheckRange(table, Base, 64) == H::Verdict::Current);
    // The producer writes the page again; its copy is not recorded (dropped as unordered, say): the old copy is older
    // than the producer.
    table.NoteMutation(Base + 8, 4, Kind::ProducerCopy, C::Reader::HandleTable);
    CHECK(H::CheckRange(table, Base, 64) == H::Verdict::Stale);
    CHECK(table.TakePending().size() == 1);
    CHECK(H::CheckRange(table, Base, 64) == H::Verdict::Stale);
    Produce(table, Base + 8, 4, 30);
    CHECK(H::CheckRange(table, Base, 64) == H::Verdict::Current);
}

TEST_CASE("handle table copies: a page registered for another reader is not a table's page", "[handle-table-copies]") {
    Table table;
    table.NoteMutation(Base, 4, Kind::ProducerCopy); // a list page's producer write
    for (const std::uint64_t page : table.TakePending()) {
        REQUIRE(table.RecordCopy(page, 10, C::WordSet{}.set(), true, 1));
    }
    REQUIRE(table.CanUseCopy(Base / C::PageSize, H::WordsOnPage(Base, 64, Base / C::PageSize)) == C::Verdict::Hit);
    CHECK(H::CheckRange(table, Base, 64) == H::Verdict::Unregistered);
}

TEST_CASE("handle table copies: a range covered in part by its copies", "[handle-table-copies]") {
    Table table;
    Register(table, Base, C::PageSize);
    C::WordSet half;
    for (std::size_t word = 0; word < C::WordsPerPage / 2; ++word) {
        half.set(word);
    }
    Produce(table, Base, C::PageSize, 10, true, half); // two buffers: only the first half copied
    CHECK(H::CheckRange(table, Base, C::PageSize / 2) == H::Verdict::Current);
    CHECK(H::CheckRange(table, Base + C::PageSize / 2 - 4, 8) == H::Verdict::Partial);
    CHECK(H::CheckRange(table, Base + C::PageSize / 2, 64) == H::Verdict::Partial);
    Table incomplete;
    Register(incomplete, Base, C::PageSize);
    Produce(incomplete, Base, C::PageSize, 10, false);
    CHECK(H::CheckRange(incomplete, Base, 64) == H::Verdict::Partial);
    // A CPU write over words of the copy trims what it covers.
    Table cpu;
    Register(cpu, Base, C::PageSize);
    Produce(cpu, Base, C::PageSize, 10);
    cpu.NoteMutation(Base + 16, 4, Kind::Cpu, C::Reader::HandleTable);
    CHECK(H::CheckRange(cpu, Base, 16) == H::Verdict::Current);
    CHECK(H::CheckRange(cpu, Base + 16, 4) == H::Verdict::Partial);
}

TEST_CASE("handle table copies: the names of the verdicts", "[handle-table-copies]") {
    CHECK(std::string{H::VerdictName(H::Verdict::Current)} == "current");
    CHECK(std::string{H::VerdictName(H::Verdict::Partial)} == "covered in part");
    CHECK(std::string{H::VerdictName(H::Verdict::Unregistered)} == "not registered");
    CHECK(std::string{H::VerdictName(H::Verdict::NoCopy)} == "registered, no copy");
    CHECK(std::string{H::VerdictName(H::Verdict::Stale)} == "changed since the copy");
}

// docs/critical-path-study.md 10.144 (HT2): the comparison of a range, as the download brought it, with its copies.
namespace {
/// The bytes of the copies and of the guest's memory, as a test sees them: both start as the same pattern, and the
/// copy of a page is the page of `copies` at the same address (the first two pages of the arrays are below Base).
struct Memory {
    static constexpr std::uint64_t Pages = 8;
    static constexpr std::uint64_t Origin = Base - 2 * C::PageSize;
    std::array<std::uint8_t, Pages * C::PageSize> copies{};
    std::array<std::uint8_t, Pages * C::PageSize> guest{};
    std::uint64_t unreadable_page{~std::uint64_t{0}};
    std::vector<std::pair<std::uint64_t, std::uint64_t>> guest_reads; ///< (address, length)

    Memory() {
        for (std::size_t i = 0; i < copies.size(); ++i) {
            copies[i] = guest[i] = static_cast<std::uint8_t>((i * 31 + 7) & 0xFF);
        }
    }
    [[nodiscard]] static std::size_t Index(std::uint64_t address) {
        REQUIRE(address >= Origin);
        return static_cast<std::size_t>(address - Origin);
    }
    H::Comparison Compare(const Table& table, std::uint64_t address, std::uint64_t size) {
        return H::CompareRange(
            table, address, size,
            [&](std::uint64_t page) -> const std::uint8_t* {
                return page == unreadable_page ? nullptr : copies.data() + Index(page * C::PageSize);
            },
            [&](std::uint64_t at, std::uint8_t* destination, std::uint64_t length) {
                guest_reads.emplace_back(at, length);
                std::copy_n(guest.data() + Index(at), length, destination);
            });
    }
};
} // namespace

TEST_CASE("handle table copies: a current range whose bytes equal the download's agrees", "[handle-table-copies]") {
    Table table;
    Memory memory;
    const std::uint64_t size = 3 * C::PageSize;
    Register(table, Base, size);
    Produce(table, Base, size, 10);
    const auto comparison = memory.Compare(table, Base, size);
    CHECK(comparison.outcome == H::Outcome::Agree);
    CHECK(comparison.bytes == size);
    // A range inside a page, and one that starts in a page and ends in the next, are compared by their own bytes.
    CHECK(memory.Compare(table, Base + 100, 40).bytes == 40);
    CHECK(memory.Compare(table, Base + C::PageSize - 8, 16).bytes == 16);
}

TEST_CASE("handle table copies: a difference in any page of a current range disagrees", "[handle-table-copies]") {
    const std::uint64_t size = 3 * C::PageSize;
    for (const std::uint64_t at :
         {Base + 5, Base + C::PageSize + 9, Base + 2 * C::PageSize + C::PageSize - 1, Base + size - 1}) {
        INFO(at);
        Table table;
        Memory memory;
        Register(table, Base, size);
        Produce(table, Base, size, 10);
        memory.guest[Memory::Index(at)] ^= 0x40;
        const auto comparison = memory.Compare(table, Base, size);
        CHECK(comparison.outcome == H::Outcome::Disagree);
        CHECK(comparison.first_difference == at);
        CHECK(comparison.bytes == at - Base);
    }
    // The copy is the one that differs: the same.
    Table table;
    Memory memory;
    Register(table, Base, size);
    Produce(table, Base, size, 10);
    memory.copies[Memory::Index(Base + C::PageSize)] ^= 1;
    CHECK(memory.Compare(table, Base, size).outcome == H::Outcome::Disagree);
}

TEST_CASE("handle table copies: only the bytes of the range are compared and read", "[handle-table-copies]") {
    Table table;
    Memory memory;
    Register(table, Base, 2 * C::PageSize);
    Produce(table, Base, 2 * C::PageSize, 10);
    // The rest of the pages differ: it is not the range's.
    memory.guest[Memory::Index(Base)] ^= 1;
    memory.guest[Memory::Index(Base + C::PageSize + 100)] ^= 1;
    memory.guest[Memory::Index(Base + 2 * C::PageSize - 1)] ^= 1;
    const auto comparison = memory.Compare(table, Base + 4, C::PageSize + 10);
    CHECK(comparison.outcome == H::Outcome::Agree);
    CHECK(comparison.bytes == C::PageSize + 10);
    // The guest was asked for the range's bytes only, page by page.
    REQUIRE(memory.guest_reads.size() == 2);
    CHECK(memory.guest_reads[0] == std::pair<std::uint64_t, std::uint64_t>{Base + 4, C::PageSize - 4});
    CHECK(memory.guest_reads[1] == std::pair<std::uint64_t, std::uint64_t>{Base + C::PageSize, 14});
}

TEST_CASE("handle table copies: a range that is not current is not compared, whatever its bytes say",
          "[handle-table-copies]") {
    const std::uint64_t size = 2 * C::PageSize;
    const auto differing = [](Memory& memory) {
        memory.guest[Memory::Index(Base + 3)] ^= 1;
        memory.guest[Memory::Index(Base + C::PageSize + 3)] ^= 1;
    };
    {
        Table table; // never registered
        Memory memory;
        differing(memory);
        CHECK(memory.Compare(table, Base, size).outcome == H::Outcome::Unregistered);
        CHECK(memory.guest_reads.empty());
    }
    {
        Table table; // registered, no producer
        Memory memory;
        differing(memory);
        Register(table, Base, size);
        CHECK(memory.Compare(table, Base, size).outcome == H::Outcome::NoCopy);
        CHECK(memory.guest_reads.empty());
    }
    {
        Table table; // a write after the copy
        Memory memory;
        differing(memory);
        Register(table, Base, size);
        Produce(table, Base, size, 10);
        table.NoteMutation(Base + 3, 4, Kind::Draw, C::Reader::HandleTable);
        table.NoteMutation(Base + C::PageSize + 3, 4, Kind::Draw, C::Reader::HandleTable);
        CHECK(memory.Compare(table, Base, size).outcome == H::Outcome::Stale);
        CHECK(memory.guest_reads.empty());
    }
    {
        Table table; // one page current, the other changed: covered in part
        Memory memory;
        differing(memory);
        Register(table, Base, size);
        Produce(table, Base, size, 10);
        table.NoteMutation(Base + C::PageSize + 3, 4, Kind::Inline, C::Reader::HandleTable);
        const auto comparison = memory.Compare(table, Base, size);
        CHECK(comparison.outcome == H::Outcome::Partial);
        CHECK(comparison.bytes == 0);
        CHECK(memory.guest_reads.empty());
    }
    {
        Table table; // an empty range
        Memory memory;
        CHECK(memory.Compare(table, Base, 0).outcome == H::Outcome::Unregistered);
    }
}

TEST_CASE("handle table copies: a copy that cannot be read yet is not compared, and a difference before it still counts",
          "[handle-table-copies]") {
    const std::uint64_t size = 3 * C::PageSize;
    Table table;
    Register(table, Base, size);
    Produce(table, Base, size, 10);
    {
        Memory memory;
        memory.unreadable_page = Base / C::PageSize + 1;
        const auto comparison = memory.Compare(table, Base, size);
        CHECK(comparison.outcome == H::Outcome::Unreadable);
        CHECK(comparison.bytes == C::PageSize); // the page before it was compared and equal
        CHECK(memory.guest_reads.size() == 1);  // nothing from the unreadable page on is read
    }
    {
        Memory memory;
        memory.unreadable_page = Base / C::PageSize + 1;
        memory.guest[Memory::Index(Base + 20)] ^= 1;
        const auto comparison = memory.Compare(table, Base, size);
        CHECK(comparison.outcome == H::Outcome::Disagree);
        CHECK(comparison.first_difference == Base + 20);
    }
    {
        Memory memory;
        memory.unreadable_page = Base / C::PageSize;
        const auto comparison = memory.Compare(table, Base, size);
        CHECK(comparison.outcome == H::Outcome::Unreadable);
        CHECK(comparison.bytes == 0);
    }
}

TEST_CASE("handle table copies: a comparison counts what it found", "[handle-table-copies]") {
    using K = H::Counter;
    const auto count = [](H::Outcome outcome, std::uint64_t bytes) {
        std::array<std::uint64_t, H::NumCounters> counters{};
        H::Count(H::Comparison{outcome, bytes, 0},
                 [&](K counter, std::uint64_t amount) { counters[static_cast<std::size_t>(counter)] += amount; });
        return counters;
    };
    const auto at = [](const auto& counters, K counter) { return counters[static_cast<std::size_t>(counter)]; };
    {
        const auto counters = count(H::Outcome::Agree, 100);
        CHECK(at(counters, K::Compared) == 1);
        CHECK(at(counters, K::Disagree) == 0);
        CHECK(at(counters, K::Bytes) == 100);
        CHECK(at(counters, K::Unreadable) == 0);
    }
    {
        const auto counters = count(H::Outcome::Disagree, 30);
        CHECK(at(counters, K::Compared) == 1);
        CHECK(at(counters, K::Disagree) == 1);
        CHECK(at(counters, K::Bytes) == 30);
    }
    const std::pair<H::Outcome, K> reasons[] = {{H::Outcome::Partial, K::Partial},
                                                {H::Outcome::Unregistered, K::Unregistered},
                                                {H::Outcome::NoCopy, K::NoCopy},
                                                {H::Outcome::Stale, K::Stale},
                                                {H::Outcome::Unreadable, K::Unreadable}};
    for (const auto& [outcome, counter] : reasons) {
        INFO(H::OutcomeName(outcome));
        const auto counters = count(outcome, 0);
        for (std::size_t i = 0; i < H::NumCounters; ++i) {
            CHECK(counters[i] == (i == static_cast<std::size_t>(counter) ? 1 : 0)); // one reason, and not compared
        }
    }
    // The bytes of the pages compared before an unreadable one are counted, and the range is not compared.
    const auto unreadable = count(H::Outcome::Unreadable, 4096);
    CHECK(at(unreadable, K::Bytes) == 4096);
    CHECK(at(unreadable, K::Compared) == 0);
}

TEST_CASE("handle table copies: the names of the outcomes and the outcome a verdict gives", "[handle-table-copies]") {
    CHECK(std::string{H::OutcomeName(H::Outcome::Agree)} == "agree");
    CHECK(std::string{H::OutcomeName(H::Outcome::Disagree)} == "disagree");
    CHECK(std::string{H::OutcomeName(H::Outcome::Partial)} == "covered in part");
    CHECK(std::string{H::OutcomeName(H::Outcome::Unregistered)} == "not registered");
    CHECK(std::string{H::OutcomeName(H::Outcome::NoCopy)} == "registered, no copy");
    CHECK(std::string{H::OutcomeName(H::Outcome::Stale)} == "changed since the copy");
    CHECK(std::string{H::OutcomeName(H::Outcome::Unreadable)} == "copy tick not done");
    CHECK(H::NotComparedOutcome(H::Verdict::Partial) == H::Outcome::Partial);
    CHECK(H::NotComparedOutcome(H::Verdict::Unregistered) == H::Outcome::Unregistered);
    CHECK(H::NotComparedOutcome(H::Verdict::NoCopy) == H::Outcome::NoCopy);
    CHECK(H::NotComparedOutcome(H::Verdict::Stale) == H::Outcome::Stale);
}

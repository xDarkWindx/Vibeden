// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.144 (HT1), against the real video_core/buffer_cache/handle_table_copies.h over the real
// list_page_copies.h table: the words a range reads on a page, the fold of the page verdicts into the range's, and the
// check of a range with the handle table reader (a copy older than its mutation, a page nobody registered, a copy
// recorded before the producer's last write, a range covered in part).

#include <cstdint>
#include <initializer_list>
#include <string>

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

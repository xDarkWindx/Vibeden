// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.42 (LW-2, step a), against the real video_core/buffer_cache/list_page_copies.h: one case
// per path that changes the content of a buffer over a list page (LW2-B1), the use rule of a copy, the retirement of
// the stagings and the tick guard.

#include <cstdint>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/buffer_cache/list_page_copies.h"

namespace {
namespace C = VideoCommon::ListPageCopies;
using Kind = C::MutationKind;
using V = C::Verdict;
using Table = C::Table<int>; // the staging reference is an int here (0 is the empty one)

constexpr std::uint64_t Page = 0x7000;

C::WordSet Words(std::size_t first, std::size_t count) {
    C::WordSet set;
    for (std::size_t i = 0; i < count; ++i) {
        set.set(first + i);
    }
    return set;
}

/// A producer wrote the page and its copy was recorded at `tick` with staging `staging` covering the whole page.
void Produce(Table& table, std::uint64_t tick, int staging, bool complete = true, C::WordSet covered = C::WordSet{}.set()) {
    table.NoteMutation(Page, 4, Kind::ProducerCopy);
    const auto pending = table.TakePending();
    REQUIRE(pending.size() == 1);
    REQUIRE(pending[0] == Page / C::PageSize);
    REQUIRE(table.RecordCopy(pending[0], tick, covered, complete, staging));
}

constexpr std::uint64_t PageIndex = Page / C::PageSize;
} // namespace

TEST_CASE("list page copies: a page nobody wrote as a producer has no copy", "[list-page-copies]") {
    Table table;
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4)) == V::FallbackNew);
    CHECK_FALSE(table.RecordCopy(PageIndex, 10, C::WordSet{}.set(), true, 1)); // never written: nothing to take
    table.NoteMutation(Page, 4, Kind::Draw);                                   // a draw is not a producer
    CHECK_FALSE(table.RecordCopy(PageIndex, 10, C::WordSet{}.set(), true, 1));
}

TEST_CASE("list page copies: ProducerCopy (compute or DMA) makes a hit; DMA over two pages queues both",
          "[list-page-copies]") {
    Table table;
    CHECK_FALSE(table.HasPending());
    Produce(table, 10, 1);
    CHECK_FALSE(table.HasPending()); // taken by Produce
    CHECK(table.CanUseCopy(PageIndex, Words(0, 16)) == V::Hit);
    table.NoteMutation(0x7FF8, 16, Kind::ProducerCopy); // crosses into the next page
    // docs/critical-path-study.md 10.168 item 2: a posted dispatch asks this before it catches R up for the copies.
    CHECK(table.HasPending());
    const auto pending = table.TakePending();
    REQUIRE(pending.size() == 2);
    CHECK(pending[0] == PageIndex);
    CHECK(pending[1] == PageIndex + 1);
    CHECK(table.CanUseCopy(PageIndex, Words(0, 16)) == V::FallbackStale); // written again, not recorded yet
    CHECK(table.TakePending().empty());
}

TEST_CASE("list page copies: a page written twice before its copy is queued once", "[list-page-copies]") {
    Table table;
    table.NoteMutation(Page, 4, Kind::ProducerCopy);
    table.NoteMutation(Page + 64, 4, Kind::ProducerCopy);
    const auto pending = table.TakePending();
    REQUIRE(pending.size() == 1);
    REQUIRE(table.RecordCopy(pending[0], 10, C::WordSet{}.set(), true, 1));
    CHECK(table.CanUseCopy(PageIndex, Words(0, 32)) == V::Hit); // both writes are inside the one copy
}

TEST_CASE("list page copies: each other GPU mutation makes the copy stale, by kind (LW2-B1)", "[list-page-copies]") {
    for (const Kind kind : {Kind::Draw, Kind::Inline, Kind::Clear, Kind::Upload, Kind::Delete}) {
        INFO(static_cast<int>(kind));
        Table table;
        Produce(table, 10, 1);
        REQUIRE(table.CanUseCopy(PageIndex, Words(0, 16)) == V::Hit);
        table.NoteMutation(Page + 8, 4, kind);
        CHECK(table.CanUseCopy(PageIndex, Words(0, 16)) == V::FallbackStale);
        CHECK(table.StaleKind(PageIndex) == kind);
        CHECK(table.TakePending().empty()); // only a producer queues a copy
        // Only a new producer clears it, with its own copy.
        Produce(table, 20, 2);
        CHECK(table.CanUseCopy(PageIndex, Words(0, 16)) == V::Hit);
    }
}

TEST_CASE("list page copies: CPU writes trim only touched GPU words", "[list-page-copies]") {
    Table table;
    Produce(table, 10, 1);
    const auto writes = table.Find(PageIndex)->writes;

    table.NoteMutation(Page + 64, 4, Kind::Cpu);
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4)) == V::Hit);
    CHECK(table.Find(PageIndex)->cpu_touched_copy);

    table.NoteMutation(Page + 4, 4, Kind::Cpu); // The aligned write retires that word from provenance.
    CHECK(table.CanUseCopy(PageIndex, Words(0, 1) | Words(2, 2)) == V::Hit);

    table.NoteMutation(Page + 9, 2, Kind::Cpu); // An unaligned write may leave the whole word in provenance.
    CHECK(table.CanUseCopy(PageIndex, Words(2, 1)) == V::FallbackIncomplete);
    CHECK(table.CanUseCopy(PageIndex, Words(3, 1)) == V::Hit);
    CHECK(table.Find(PageIndex)->writes == writes);
    CHECK(table.TakePending().empty());
}

TEST_CASE("list page copies: CPU writes after a producer also trim its pending copy", "[list-page-copies]") {
    Table table;
    table.NoteMutation(Page, 4, Kind::ProducerCopy);
    table.NoteMutation(Page + C::PageSize, 4, Kind::ProducerCopy);
    table.NoteMutation(Page + C::PageSize - 1, 2, Kind::Cpu);
    CHECK(table.TakePending().size() == 2);
    REQUIRE(table.RecordCopy(PageIndex, 10, C::WordSet{}.set(), true, 1));
    REQUIRE(table.RecordCopy(PageIndex + 1, 10, C::WordSet{}.set(), true, 2));
    CHECK(table.CanUseCopy(PageIndex, Words(C::WordsPerPage - 1, 1)) == V::FallbackIncomplete);
    CHECK(table.CanUseCopy(PageIndex + 1, Words(0, 1)) == V::FallbackIncomplete);
    CHECK(table.Find(PageIndex + 1)->cpu_touched_copy);
    CHECK(table.Find(PageIndex + 1)->cpu_cleared_since_producer.none());

    table.NoteMutation(Page, 4, Kind::ProducerCopy);
    table.NoteMutation(Page, 4, Kind::Cpu);
    Produce(table, 20, 3);
    CHECK(table.CanUseCopy(PageIndex, Words(0, 1)) == V::Hit);
    CHECK_FALSE(table.Find(PageIndex)->cpu_touched_copy);
}

TEST_CASE("list page copies: a mutation between the producer and its copy keeps the page stale", "[list-page-copies]") {
    Table table;
    table.NoteMutation(Page, 4, Kind::ProducerCopy);
    table.NoteMutation(Page, 4, Kind::Draw); // R has not played this draw yet: the copy cannot hold it
    const auto pending = table.TakePending();
    REQUIRE(pending.size() == 1);
    REQUIRE(table.RecordCopy(pending[0], 10, C::WordSet{}.set(), true, 1));
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4)) == V::FallbackStale);
    // A draw BEFORE the producer is inside the copy: the producer's copy comes after it in the same stream.
    Table before;
    before.NoteMutation(Page, 4, Kind::Draw);
    Produce(before, 11, 2);
    CHECK(before.CanUseCopy(PageIndex, Words(0, 4)) == V::Hit);
}

TEST_CASE("list page copies: an incomplete or partial copy does not serve the GPU's words", "[list-page-copies]") {
    Table table;
    Produce(table, 10, 1, false, C::WordSet{}.set()); // a piece was not covered
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4)) == V::FallbackIncomplete);
    Table partial;
    Produce(partial, 10, 1, true, Words(0, 512)); // two buffers: only the first half copied
    CHECK(partial.CanUseCopy(PageIndex, Words(0, 512)) == V::Hit);
    CHECK(partial.CanUseCopy(PageIndex, Words(500, 20)) == V::FallbackIncomplete);
    CHECK(partial.CanUseCopy(PageIndex, Words(600, 1)) == V::FallbackIncomplete);
}

TEST_CASE("list page copies: a newer copy retires the older staging with the older tick", "[list-page-copies]") {
    Table table;
    Produce(table, 10, 1);
    Produce(table, 20, 2);
    CHECK(table.RetiredCount() == 1);
    CHECK(table.Find(PageIndex)->staging == 2);
    CHECK(table.Find(PageIndex)->copy_tick == 20);
    // Retired only when the GPU is done with the tick of that copy.
    CHECK(table.CollectRetireable([](std::uint64_t tick) { return tick >= 15; }).empty());
    CHECK(table.RetiredCount() == 1);
    const auto freed = table.CollectRetireable([](std::uint64_t tick) { return tick <= 10; });
    REQUIRE(freed.size() == 1);
    CHECK(freed[0] == 1);
    CHECK(table.RetiredCount() == 0);
}

TEST_CASE("list page copies: Delete and Clear retire the stagings, none is freed before its tick", "[list-page-copies]") {
    Table table;
    Produce(table, 10, 1);
    table.NoteMutation(Page, 4, Kind::Delete);
    CHECK(table.RetiredCount() == 1);
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4)) == V::FallbackStale);
    Produce(table, 30, 3); // the same page written again after the delete: a hit again with the new staging
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4)) == V::Hit);
    table.Clear();
    CHECK(table.PageCount() == 0);
    CHECK(table.RetiredCount() == 2);
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4)) == V::FallbackNew);
    CHECK(table.CollectRetireable([](std::uint64_t tick) { return tick < 20; }).size() == 1);
    CHECK(table.CollectRetireable([](std::uint64_t) { return true; }).size() == 1);
}

TEST_CASE("list page copies: the front waits only for a tick of a closed chunk", "[list-page-copies]") {
    CHECK(C::TickSubmitted(9, 10));
    CHECK_FALSE(C::TickSubmitted(10, 10)); // the open chunk
    CHECK_FALSE(C::TickSubmitted(11, 10));
}

// docs/critical-path-study.md 10.144 (HT1): the second reader of the copies, the table of texture handles.
namespace {
using Reader = C::Reader;

/// A producer wrote the page and its copy was recorded, as Produce, over a page registered for the handle table.
void ProduceForTable(Table& table, std::uint64_t tick, int staging) {
    table.NoteMutation(Page, 4, Kind::ProducerCopy, Reader::HandleTable);
    const auto pending = table.TakePending();
    REQUIRE(pending.size() == 1);
    REQUIRE(table.RecordCopy(pending[0], tick, C::WordSet{}.set(), true, staging));
}
} // namespace

TEST_CASE("list page copies: Register makes pages of a reader, once, up to its limit", "[list-page-copies]") {
    Table table;
    std::vector<std::uint64_t> added;
    const auto on_new = [&](std::uint64_t page) { added.push_back(page); };
    // 0x7FF0 to 0x8010 crosses two pages.
    auto registered = table.Register(0x7FF0, 0x20, Reader::HandleTable, 8, on_new);
    CHECK(registered.added == 2);
    CHECK(registered.refused == 0);
    CHECK(added == std::vector<std::uint64_t>{0x7, 0x8});
    CHECK(table.RegisteredCount(Reader::HandleTable) == 2);
    CHECK(table.RegisteredCount(Reader::List) == 0);
    // Again, and one page more: only the new one is told.
    added.clear();
    registered = table.Register(0x7FF0, 0x1020, Reader::HandleTable, 8, on_new);
    CHECK(registered.added == 1);
    CHECK(added == std::vector<std::uint64_t>{0x9});
    // The limit refuses the pages past it and counts them, never registers them.
    added.clear();
    registered = table.Register(0x20000, 0x4000, Reader::HandleTable, 5, on_new);
    CHECK(registered.added == 2);
    CHECK(registered.refused == 2);
    CHECK(added == std::vector<std::uint64_t>{0x20, 0x21});
    CHECK(table.RegisteredCount(Reader::HandleTable) == 5);
    CHECK(table.CanUseCopy(0x22, Words(0, 4), Reader::HandleTable) == V::FallbackUnregistered);
    CHECK(table.Register(0x30000, 0, Reader::HandleTable, 100, on_new).added == 0); // an empty range registers nothing
    table.Clear();
    CHECK(table.RegisteredCount(Reader::HandleTable) == 0);
}

TEST_CASE("list page copies: a page registered for one reader does not answer for the other", "[list-page-copies]") {
    Table table;
    Produce(table, 10, 1); // a list page
    CHECK(table.CanUseCopy(PageIndex, Words(0, 16)) == V::Hit);
    CHECK(table.CanUseCopy(PageIndex, Words(0, 16), Reader::HandleTable) == V::FallbackUnregistered);
    CHECK(table.RegisteredCount(Reader::List) == 1);

    Table handles;
    handles.Register(Page, 16, Reader::HandleTable, 8, [](std::uint64_t) {});
    ProduceForTable(handles, 10, 1);
    CHECK(handles.CanUseCopy(PageIndex, Words(0, 16), Reader::HandleTable) == V::Hit);
    // The page is not a list page: the list reader finds no copy for it, and a page nobody registered is no one's.
    CHECK(handles.CanUseCopy(PageIndex, Words(0, 16)) == V::FallbackNew);
    CHECK(handles.CanUseCopy(PageIndex + 5, Words(0, 16), Reader::HandleTable) == V::FallbackUnregistered);
}

TEST_CASE("list page copies: a mutation is one for every reader of the page; the copy is the page's", "[list-page-copies]") {
    Table table;
    table.Register(Page, 16, Reader::HandleTable, 8, [](std::uint64_t) {});
    table.NoteMutation(Page, 4, Kind::ProducerCopy); // noted for the list reader: the table reads the same page
    const auto pending = table.TakePending();
    REQUIRE(pending.size() == 1);
    REQUIRE(table.RecordCopy(pending[0], 10, C::WordSet{}.set(), true, 1));
    CHECK(table.Find(PageIndex)->readers == 3); // both
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4)) == V::Hit);
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4), Reader::HandleTable) == V::Hit);
    table.NoteMutation(Page + 8, 4, Kind::Draw, Reader::HandleTable);
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4)) == V::FallbackStale);
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4), Reader::HandleTable) == V::FallbackStale);
    CHECK(table.StaleKind(PageIndex) == Kind::Draw);
}

TEST_CASE("list page copies: the handle table's copy is refused after a mutation, and before its producer's copy",
          "[list-page-copies]") {
    for (const Kind kind : {Kind::Draw, Kind::Inline, Kind::Clear, Kind::Upload, Kind::Delete}) {
        INFO(static_cast<int>(kind));
        Table table;
        table.Register(Page, 16, Reader::HandleTable, 8, [](std::uint64_t) {});
        ProduceForTable(table, 10, 1);
        REQUIRE(table.CanUseCopy(PageIndex, Words(0, 4), Reader::HandleTable) == V::Hit);
        table.NoteMutation(Page + 8, 4, kind, Reader::HandleTable);
        CHECK(table.CanUseCopy(PageIndex, Words(0, 4), Reader::HandleTable) == V::FallbackStale);
        ProduceForTable(table, 20, 2); // a new producer's copy makes it current again
        CHECK(table.CanUseCopy(PageIndex, Words(0, 4), Reader::HandleTable) == V::Hit);
    }
    // The producer wrote again and its copy is not recorded yet (the page is pending, or was dropped as unordered): the
    // copy of the earlier producer is older than the producer and does not stand for the page.
    Table table;
    table.Register(Page, 16, Reader::HandleTable, 8, [](std::uint64_t) {});
    ProduceForTable(table, 10, 1);
    table.NoteMutation(Page + 64, 4, Kind::ProducerCopy, Reader::HandleTable);
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4), Reader::HandleTable) == V::FallbackStale);
    CHECK(table.TakePending().size() == 1);
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4), Reader::HandleTable) == V::FallbackStale); // taken, never recorded
}

TEST_CASE("list page copies: a registered handle table page with no producer copy is new, not current", "[list-page-copies]") {
    Table table;
    table.Register(Page, 16, Reader::HandleTable, 8, [](std::uint64_t) {});
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4), Reader::HandleTable) == V::FallbackNew);
    table.NoteMutation(Page, 4, Kind::Draw, Reader::HandleTable); // a draw is not a producer
    CHECK(table.CanUseCopy(PageIndex, Words(0, 4), Reader::HandleTable) == V::FallbackStale);
    CHECK_FALSE(table.RecordCopy(PageIndex, 10, C::WordSet{}.set(), true, 1));
}

// docs/critical-path-study.md 10.156: a write over many registered pages queues each once, and the membership is reset by
// TakePending (the FE load hang of 10.155 was a linear search of the list per page).
TEST_CASE("list page copies: a write over 1024 registered pages queues each page once", "[list-page-copies]") {
    Table table;
    constexpr std::uint64_t Pages = 1024;
    constexpr std::uint64_t Base = 0x100000;
    CHECK(table.Register(Base, Pages * C::PageSize, Reader::HandleTable, Pages, [](std::uint64_t) {}).added == Pages);
    table.NoteMutation(Base, Pages * C::PageSize, Kind::ProducerCopy, Reader::HandleTable);
    table.NoteMutation(Base, Pages * C::PageSize, Kind::ProducerCopy, Reader::HandleTable); // the same pages again
    auto pending = table.TakePending();
    REQUIRE(pending.size() == Pages);
    for (std::uint64_t i = 0; i < Pages; ++i) {
        CHECK(pending[i] == Base / C::PageSize + i); // in the order first written, once each
    }
    CHECK(table.TakePending().empty());
    // Taken pages are no longer queued: the next producer write queues them again.
    table.NoteMutation(Base, 2 * C::PageSize, Kind::ProducerCopy, Reader::HandleTable);
    pending = table.TakePending();
    CHECK(pending == std::vector<std::uint64_t>{Base / C::PageSize, Base / C::PageSize + 1});
}

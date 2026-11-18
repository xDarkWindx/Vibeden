// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The region bookkeeping and page decision (StepFor, CommitPageWith, with a fake host) of the Windows fault handler of SparseLargeVector (game-notes.md G1) and the zeroing
// of ZeroRegion. The handler itself and the decommit it no longer does only exist on Windows; what runs here is the
// pure region logic it uses and the values ZeroRegion leaves.

#include <array>
#include <functional>
#include <catch2/catch_test_macros.hpp>

#include "common/sparse_large_vector.h"

namespace {
using namespace Common::SparseVectorRegion;
constexpr u64 Bits = 12;
} // namespace

TEST_CASE("A sparse vector region ends before the first page past the vector", "[sparse-large-vector]") {
    constexpr u64 base = 0x1bf78be0000;
    const auto region = Of(base, 0x5000, Bits);
    REQUIRE(region == Pages{base >> Bits, (base >> Bits) + 5});
    REQUIRE(Contains(region, base >> Bits));
    REQUIRE(Contains(region, (base >> Bits) + 4));
    // The page right after belongs to whatever the host reserved there (before: <=, committed as zeros).
    REQUIRE_FALSE(Contains(region, (base >> Bits) + 5));
    REQUIRE_FALSE(Contains(region, (base >> Bits) - 1));
}

TEST_CASE("A freed sparse vector is found by its base page", "[sparse-large-vector]") {
    constexpr u64 base = 0x299741d0000;
    const auto region = Of(base, 0x10000, Bits);
    REQUIRE(StartsAt(region, base, Bits));
    // Before, the base in bytes was compared with the first page: a region never matched and stayed in the list.
    REQUIRE(region.first != base);
    REQUIRE_FALSE(StartsAt(region, base + 0x1000, Bits));
    REQUIRE_FALSE(StartsAt(Of(base + 0x10000, 0x1000, Bits), base, Bits));
}

TEST_CASE("ZeroRegion zeroes exactly its range, whole pages included", "[sparse-large-vector]") {
    const u64 per_page = Common::HostPageSize / sizeof(u64);
    Common::SparseLargeVector<u64> vector(per_page * 4);
    for (u64 i = 0; i < per_page * 4; ++i) {
        vector.Set(i, i + 1);
    }
    // Half of page 0, all of pages 1 and 2, a quarter of page 3.
    const u64 start = per_page / 2;
    const u64 end = per_page * 3 + per_page / 4;
    vector.ZeroRegion(start, end);
    for (u64 i = 0; i < per_page * 4; ++i) {
        INFO("index " << i);
        REQUIRE(vector[i] == (i >= start && i < end ? 0 : i + 1));
    }
    // The zeroed pages stay usable for the next mapping.
    vector.Set(per_page + 7, 99);
    REQUIRE(vector[per_page + 7] == 99);
}

TEST_CASE("A read request never downgrades a committed read-write page", "[sparse-large-vector]") {
    // committed, reserved, readable, writable, write
    REQUIRE(StepFor(true, false, true, true, false) == PageStep::Keep);
    REQUIRE(StepFor(true, false, true, true, true) == PageStep::Keep);
}

TEST_CASE("The page step table of the fault handler", "[sparse-large-vector]") {
    // A read-only committed page is upgraded by a write, kept by a read.
    REQUIRE(StepFor(true, false, true, false, true) == PageStep::Protect);
    REQUIRE(StepFor(true, false, true, false, false) == PageStep::Keep);
    // A committed page with no access is protected for either request.
    REQUIRE(StepFor(true, false, false, false, false) == PageStep::Protect);
    REQUIRE(StepFor(true, false, false, false, true) == PageStep::Protect);
    // Reserved pages commit, anything else is refused.
    REQUIRE(StepFor(false, true, false, false, false) == PageStep::Commit);
    REQUIRE(StepFor(false, true, false, false, true) == PageStep::Commit);
    REQUIRE(StepFor(false, false, false, false, false) == PageStep::Refuse);
    REQUIRE(StepFor(false, false, false, false, true) == PageStep::Refuse);
}

namespace {
// A simulated host page: what VirtualQuery shows and what the vector's own writable bit says. `between` runs after
// Query and before Commit/Protect, where the racing writer of game-notes.md G1.7 gets in.
struct FakeOps {
    bool committed = false;
    bool reserved = true;
    bool readable = false;
    bool writable = false;
    bool published = false; // the vector's committed (writable) bit
    bool query_fails = false;
    bool commit_fails = false;
    bool protect_fails = false;
    int commits = 0;
    int protects = 0;
    int refusals = 0;
    std::function<void(FakeOps&)> between;

    PageInfo Query(uintptr_t) {
        PageInfo info{!query_fails, committed, reserved, readable, writable};
        if (between) {
            between(*this);
        }
        return info;
    }
    bool Commit(uintptr_t, bool rw) {
        ++commits;
        if (commit_fails) {
            return false;
        }
        committed = true;
        reserved = false;
        readable = true;
        writable = rw; // VirtualAlloc resets the protection
        return true;
    }
    bool Protect(uintptr_t, bool rw) {
        ++protects;
        if (protect_fails) {
            return false;
        }
        readable = true;
        writable = rw;
        return true;
    }
    void Refuse(uintptr_t) { ++refusals; }
    // The write path: CommitPage commits read-write and publishes the bit.
    void Writer() {
        committed = true;
        reserved = false;
        readable = true;
        writable = true;
        published = true;
    }
    // Set / ZeroRegion write to the page: fine only if the bit set implies a writable page.
    bool WriteOk() const { return !published || (committed && writable); }
};
} // namespace

TEST_CASE("A read racing the writer cannot leave a published page read-only", "[sparse-large-vector]") {
    FakeOps ops;
    ops.between = [](FakeOps& o) { o.Writer(); }; // after the read saw MEM_RESERVE
    REQUIRE(CommitPageWith(ops, 0x1000, false));
    REQUIRE(ops.published);
    REQUIRE(ops.writable);
    REQUIRE(ops.WriteOk());
}

TEST_CASE("The fault handler commits a read as a writable zero page", "[sparse-large-vector]") {
    FakeOps ops;
    REQUIRE(CommitPageWith(ops, 0x1000, false));
    REQUIRE(ops.committed);
    REQUIRE(ops.writable);
    // A Set after the read finds it writable and keeps it.
    REQUIRE(CommitPageWith(ops, 0x1000, true));
    REQUIRE(ops.protects == 0);
    REQUIRE(ops.commits == 1);
}

TEST_CASE("The neighbour read keeps a read-write page through CommitPageWith", "[sparse-large-vector]") {
    FakeOps ops;
    ops.Writer();
    REQUIRE(CommitPageWith(ops, 0x1000, false));
    REQUIRE(ops.protects == 0);
    REQUIRE(ops.commits == 0);
    REQUIRE(ops.WriteOk());
    REQUIRE(CommitPageWith(ops, 0x1000, true));
    REQUIRE(ops.protects == 0);
}

TEST_CASE("A committed read-only page is made writable by a write request", "[sparse-large-vector]") {
    FakeOps ops;
    ops.committed = true;
    ops.reserved = false;
    ops.readable = true;
    ops.writable = false;
    REQUIRE(CommitPageWith(ops, 0x1000, true));
    REQUIRE(ops.writable);
    REQUIRE(ops.protects == 1);
}

TEST_CASE("The fault handler refuses unmapped pages and reports host failures", "[sparse-large-vector]") {
    FakeOps unmapped;
    unmapped.reserved = false;
    REQUIRE_FALSE(CommitPageWith(unmapped, 0x1000, false));
    REQUIRE(unmapped.refusals == 1);
    REQUIRE(unmapped.commits == 0);

    FakeOps query_fails;
    query_fails.query_fails = true;
    REQUIRE(CommitPageWith(query_fails, 0x1000, false)); // commits anyway
    REQUIRE(query_fails.commits == 1);

    FakeOps commit_fails;
    commit_fails.commit_fails = true;
    REQUIRE_FALSE(CommitPageWith(commit_fails, 0x1000, true));

    FakeOps protect_fails;
    protect_fails.committed = true;
    protect_fails.reserved = false;
    protect_fails.readable = true;
    protect_fails.protect_fails = true;
    REQUIRE_FALSE(CommitPageWith(protect_fails, 0x1000, true));
}

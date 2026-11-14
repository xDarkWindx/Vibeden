// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// docs/speed-round.md V7.2 item 3 against the real video_core/pipeline_cache_compaction.h: which records of the disk
// pipeline cache file a load rewrites it without. Run by tools/frame-stats-harness (-O2, TSan, ASan+UBSan) and by the
// emulator's test target; mutations in tools/frame-stats-harness/compaction-mutants.sh.
#include <cstdint>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/pipeline_cache_compaction.h"
using namespace VideoCommon::PipelineCacheCompaction;

namespace {
constexpr std::uint64_t Header = 12;

/// Records of the given sizes laid end to end after the header, with their groups and outcomes.
struct File {
    std::vector<Record> records;
    std::uint64_t size = Header;
    File& Add(std::uint64_t bytes, std::uint32_t group, Outcome outcome) {
        records.push_back({.begin = size, .end = size + bytes, .group = group, .outcome = outcome});
        size += bytes;
        return *this;
    }
    Plan Make(bool stopped = false, bool read_to_end = true) const {
        return MakePlan(records, Header, size, stopped, read_to_end);
    }
};
} // namespace

TEST_CASE("Compaction: a file whose records all built is kept as it is", "[pipeline-cache-compaction]") {
    const Plan plan = File{}.Add(100, 0, Outcome::Built).Add(50, 1, Outcome::Built).Make();
    CHECK_FALSE(plan.rewrite);
    CHECK(plan.reason.empty());
    CHECK(plan.removed == 0);
    CHECK(plan.bytes_before == 162);
    CHECK(plan.bytes_after == 162);
    CHECK(plan.keep.empty());
}

TEST_CASE("Compaction: failed and stale records go, the rest is kept in order with the header",
          "[pipeline-cache-compaction]") {
    const Plan plan = File{}
                          .Add(100, 0, Outcome::Built)
                          .Add(40, 1, Outcome::Failed)
                          .Add(30, NoGroup, Outcome::Stale)
                          .Add(20, 2, Outcome::Built)
                          .Add(10, 3, Outcome::Failed)
                          .Make();
    REQUIRE(plan.rewrite);
    CHECK(plan.reason.empty());
    CHECK(plan.removed == 3);
    CHECK(plan.removed_failed == 2);
    CHECK(plan.removed_stale == 1);
    CHECK(plan.removed_duplicates == 0);
    // Header and the first record merge; the record after the two removed ones is a range of its own.
    CHECK(plan.keep == std::vector<Range>{{0, 112}, {182, 202}});
    CHECK(plan.bytes_before == 212);
    CHECK(plan.bytes_after == 132);
}

TEST_CASE("Compaction: of a repeated key the last record that did not fail stays", "[pipeline-cache-compaction]") {
    SECTION("an old failing record and its newer write: the newer one stays") {
        const Plan plan = File{}.Add(100, 7, Outcome::Failed).Add(90, 7, Outcome::Duplicate).Make();
        REQUIRE(plan.rewrite);
        CHECK(plan.removed_failed == 1);
        CHECK(plan.removed_duplicates == 0);
        CHECK(plan.keep == std::vector<Range>{{0, 12}, {112, 202}});
    }
    SECTION("two records that built: the last one stays") {
        const Plan plan = File{}.Add(100, 7, Outcome::Built).Add(5, 8, Outcome::Built).Add(90, 7, Outcome::Built).Make();
        REQUIRE(plan.rewrite);
        CHECK(plan.removed_duplicates == 1);
        CHECK(plan.keep == std::vector<Range>{{0, 12}, {112, 207}});
    }
    SECTION("a newer write that failed does not replace the one that built") {
        const Plan plan = File{}.Add(100, 7, Outcome::Built).Add(90, 7, Outcome::Failed).Make();
        REQUIRE(plan.rewrite);
        CHECK(plan.removed_failed == 1);
        CHECK(plan.removed_duplicates == 0);
        CHECK(plan.keep == std::vector<Range>{{0, 112}});
        CHECK(plan.bytes_after == 112);
    }
    SECTION("records of no group are never duplicates of each other") {
        const Plan plan = File{}.Add(10, NoGroup, Outcome::Built).Add(10, NoGroup, Outcome::Built).Make();
        CHECK_FALSE(plan.rewrite);
        CHECK(plan.removed == 0);
    }
}

TEST_CASE("Compaction: a record skipped for a device feature stays", "[pipeline-cache-compaction]") {
    const Plan plan = File{}.Add(100, 0, Outcome::Device).Add(40, 1, Outcome::Failed).Add(60, 2, Outcome::Device).Make();
    REQUIRE(plan.rewrite);
    CHECK(plan.removed == 1);
    CHECK(plan.keep == std::vector<Range>{{0, 112}, {152, 212}});
}

TEST_CASE("Compaction: a stopped or partial load, a pending record or ranges that do not cover the file rewrite "
          "nothing, and say why",
          "[pipeline-cache-compaction]") {
    File file;
    file.Add(100, 0, Outcome::Failed).Add(50, 1, Outcome::Built);
    const auto none = [](const Plan& plan, std::string_view reason) {
        CHECK_FALSE(plan.rewrite);
        CHECK(plan.reason == reason);
        CHECK(plan.keep.empty());
        CHECK(plan.bytes_after == plan.bytes_before);
    };
    none(file.Make(true, true), ReasonStopped);
    none(file.Make(true, false), ReasonStopped);
    none(file.Make(false, false), ReasonNotRead);
    {
        File pending = file;
        pending.Add(10, 2, Outcome::Pending);
        none(pending.Make(), ReasonPending);
    }
    {
        File gap = file;
        gap.records[1].begin += 1;
        none(gap.Make(), ReasonRanges);
    }
    {
        File empty_record = file;
        empty_record.records[1].end = empty_record.records[1].begin;
        empty_record.size = empty_record.records[1].end;
        none(empty_record.Make(), ReasonRanges);
    }
    none(MakePlan(file.records, Header, file.size + 4, false, true), ReasonRanges); // trailing bytes
    none(MakePlan(file.records, Header + 1, file.size, false, true), ReasonRanges); // other header
}

TEST_CASE("Compaction: an empty file of only a header is kept", "[pipeline-cache-compaction]") {
    const Plan plan = MakePlan({}, Header, Header, false, true);
    CHECK_FALSE(plan.rewrite);
    CHECK(plan.reason.empty());
    CHECK(plan.bytes_before == Header);
}

TEST_CASE("Compaction: only a failed earlier record hands its key to a later one in the same load",
          "[pipeline-cache-compaction]") {
    // V7.2 item 4.
    CHECK(ReplacesEarlier(Outcome::Failed));
    for (const Outcome outcome :
         {Outcome::Pending, Outcome::Built, Outcome::Stale, Outcome::Device, Outcome::Duplicate}) {
        CHECK_FALSE(ReplacesEarlier(outcome));
    }
}

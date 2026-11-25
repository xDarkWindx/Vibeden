// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// D5 (docs/ocarina-walk-design.md 30 and 31) against the real video_core/fence_wait_stats.h.
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>
#include <catch2/catch_test_macros.hpp>
#include "video_core/fence_wait_stats.h"
using namespace VideoCommon::FenceWaitStats;

namespace {
bool Has(const WaitNote& note, Reason reason) {
    return note.reasons[static_cast<std::size_t>(reason)];
}
} // namespace

TEST_CASE("Fence wait is quiet only with nothing in flight and no fence work pending", "[fence-wait-stats]") {
    CHECK(IsQuiet(FenceWork{}));
    // A coalesced mark alone has no operation left: still quiet (Fritchii's FencesQuiet).
    CHECK(IsQuiet(FenceWork{.coalesced_pending = true}));
    CHECK_FALSE(IsQuiet(FenceWork{.fences_in_flight = true}));
    CHECK_FALSE(IsQuiet(FenceWork{.uncommitted_operations = true}));
    CHECK_FALSE(IsQuiet(FenceWork{.committed_flushes = true}));
    CHECK_FALSE(IsQuiet(FenceWork{.uncommitted_flushes = true}));
}

TEST_CASE("Pending downloads and pending query flushes are told apart, committed or not (32.177)", "[fence-wait-stats]") {
    CHECK_FALSE(DownloadPending(FenceWork{}));
    CHECK_FALSE(QueryFlushPending(FenceWork{}));
    CHECK(DownloadPending(FenceWork{.committed_downloads = true}));
    CHECK(DownloadPending(FenceWork{.uncommitted_downloads = true}));
    CHECK_FALSE(QueryFlushPending(FenceWork{.committed_downloads = true, .uncommitted_downloads = true}));
    CHECK(QueryFlushPending(FenceWork{.committed_queries = true}));
    CHECK(QueryFlushPending(FenceWork{.uncommitted_queries = true}));
    CHECK_FALSE(DownloadPending(FenceWork{.committed_queries = true, .uncommitted_queries = true}));
    // The old fields alone say neither: they do not tell the caches apart.
    CHECK_FALSE(DownloadPending(FenceWork{.fences_in_flight = true, .uncommitted_operations = true,
                                          .committed_flushes = true, .uncommitted_flushes = true}));
}

TEST_CASE("The deliver modes' reasons keep each field of the fence work apart (32.177)", "[fence-wait-stats]") {
    const auto only = [](DeliverReason reason) {
        DeliverReasons reasons{};
        reasons[static_cast<std::size_t>(reason)] = true;
        return reasons;
    };
    CHECK(ReasonsOf(FenceWork{}) == DeliverReasons{});
    // The old flush fields and the coalesced mark are not among them: the split fields say which cache.
    CHECK(ReasonsOf(FenceWork{.committed_flushes = true, .uncommitted_flushes = true, .coalesced_pending = true}) ==
          DeliverReasons{});
    CHECK(ReasonsOf(FenceWork{.committed_downloads = true}) == only(DeliverReason::CommittedDownloads));
    CHECK(ReasonsOf(FenceWork{.uncommitted_downloads = true}) == only(DeliverReason::UncommittedDownloads));
    CHECK(ReasonsOf(FenceWork{.committed_queries = true}) == only(DeliverReason::CommittedQueries));
    CHECK(ReasonsOf(FenceWork{.uncommitted_queries = true}) == only(DeliverReason::UncommittedQueries));
    CHECK(ReasonsOf(FenceWork{.fences_in_flight = true}) == only(DeliverReason::FencesInFlight));
    CHECK(ReasonsOf(FenceWork{.uncommitted_operations = true}) == only(DeliverReason::UncommittedOperations));
}

TEST_CASE("Fence wait classification keeps each pending reason and the unknown backend apart", "[fence-wait-stats]") {
    CHECK(Classify(std::nullopt).kind == WaitNote::Kind::Unknown);
    const WaitNote quiet = Classify(FenceWork{.coalesced_pending = true});
    CHECK(quiet.kind == WaitNote::Kind::Quiet);
    CHECK(quiet.coalesced);
    for (std::size_t i = 0; i < quiet.reasons.size(); ++i) CHECK_FALSE(quiet.reasons[i]);

    const WaitNote flight = Classify(FenceWork{.fences_in_flight = true, .uncommitted_flushes = true});
    CHECK(flight.kind == WaitNote::Kind::Pending);
    CHECK_FALSE(flight.coalesced);
    CHECK(Has(flight, Reason::FencesInFlight));
    CHECK_FALSE(Has(flight, Reason::UncommittedOperations));
    CHECK_FALSE(Has(flight, Reason::CommittedFlushes));
    CHECK(Has(flight, Reason::UncommittedFlushes));

    const WaitNote operations = Classify(FenceWork{.uncommitted_operations = true, .committed_flushes = true});
    CHECK(operations.kind == WaitNote::Kind::Pending);
    CHECK_FALSE(Has(operations, Reason::FencesInFlight));
    CHECK(Has(operations, Reason::UncommittedOperations));
    CHECK(Has(operations, Reason::CommittedFlushes));
    CHECK_FALSE(Has(operations, Reason::UncommittedFlushes));
}

TEST_CASE("Fence wait report gives each field as a rate", "[fence-wait-stats]") {
    Totals t{};
    t.quiet = 4;
    t.pending = 8;
    t.reasons = {12, 16, 20, 24};
    t.unknown = 28;
    t.coalesced = 32;
    t.pending_bytes = 4096;
    t.pending_batches = 36;
    t.quiet_bytes = 40;
    t.pending_image_bytes = 8192;
    t.quiet_image_bytes = 48;
    t.quiet_batches = 44;
    t.pending_wait_us = 52.0;
    t.quiet_wait_us = 56.0;
    t.quiet_skipped = 60;
    t.deliver_forced = 64;
    t.deliver_skipped = 68;
    t.deliver_skipped_quiet = 72;
    t.deliver_forced_reasons = {76, 80, 84, 88, 92, 96};
    t.deliver_skipped_reasons = {100, 104, 108, 112, 116, 120};
    CHECK(Report(t, 4.0) ==
          "Acquire fence waits (D5): quiet 1/s, pending 2/s (fences in flight 3/s, uncommitted operations 4/s, "
          "committed flushes 5/s, uncommitted flushes 6/s), unknown 7/s, coalesced mark 8/s; delivered by pending "
          "waits 1024 buffer download bytes/s, 2048 guest-size bytes of images written back/s (a ceiling: it includes "
          "linear padding) and 9 query batches completed on the host/s; by quiet waits 10 buffer bytes/s, 12 image "
          "bytes/s and 11 batches/s; forced wait time: pending 13 us/s, quiet 14 us/s; quiet waits skipped "
          "(native_acquire_fences=quiet) 15/s; deliver modes: forced 16/s (committed downloads 19/s, uncommitted "
          "downloads 20/s, committed queries 21/s, uncommitted queries 22/s, fences in flight 23/s, uncommitted "
          "operations 24/s), skipped 17/s (committed downloads 25/s, uncommitted downloads 26/s, committed queries "
          "27/s, uncommitted queries 28/s, fences in flight 29/s, uncommitted operations 30/s, nothing pending 18/s)");
}

TEST_CASE("A query batch started before the baseline counts once it completes during the wait", "[fence-wait-stats]") {
    // Walk-B7: the fence thread is inside the batch when the front reads its baseline; the batch completes while the
    // front waits. The batch must show in the difference, so it is counted after it ran, not when it began.
    std::atomic<std::uint64_t> delivered{};
    std::mutex mutex;
    std::condition_variable changed;
    bool entered = false, release = false, done = false;
    std::thread fence_thread{[&] {
        RunQueryBatch(
            [&] {
                std::unique_lock lock{mutex};
                entered = true;
                changed.notify_all();
                changed.wait(lock, [&] { return release; });
                done = true;
            },
            &delivered);
    }};
    std::uint64_t baseline{};
    {
        std::unique_lock lock{mutex};
        changed.wait(lock, [&] { return entered; });
        baseline = delivered.load(std::memory_order_relaxed);
        CHECK_FALSE(done);
        release = true;
        changed.notify_all();
    }
    fence_thread.join();
    CHECK(done);
    CHECK(delivered.load(std::memory_order_relaxed) - baseline == 1);
    // With the statistics off nothing is counted and the batch still runs.
    bool ran = false;
    RunQueryBatch([&] { ran = true; }, nullptr);
    CHECK(ran);
}

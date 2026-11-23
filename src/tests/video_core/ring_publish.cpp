// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "video_core/ring_publish.h"

namespace {

namespace R = VideoCommon::RingPublish;

struct Load {
    std::uint64_t value;
    int calls = 0;
    std::uint64_t operator()() {
        ++calls;
        return value;
    }
};

} // namespace

TEST_CASE("RingPublish: batch publishes at publish_every; back-idle also at AfterIdle words when the back waits at the "
          "published position",
          "[ring-publish]") {
    // Batch: only the count decides; the back's atomic is never loaded.
    {
        Load idle{100};
        CHECK(R::AfterCommit(R::Mode::Batch, 100 + 255, 100, 256, idle) == R::Cause::None);
        CHECK(R::AfterCommit(R::Mode::Batch, 100 + 256, 100, 256, idle) == R::Cause::Batch);
        CHECK(R::AfterCommit(R::Mode::Batch, 100 + 8, 100, 256, idle) == R::Cause::None);
        CHECK(idle.calls == 0);
    }
    // Back-idle: below AfterIdle nothing (and no load); at AfterIdle with the back waiting at `published`, publish.
    {
        Load idle{100};
        CHECK(R::AfterCommit(R::Mode::BackIdle, 100 + R::AfterIdle - 1, 100, 256, idle) == R::Cause::None);
        CHECK(idle.calls == 0);
        CHECK(R::AfterCommit(R::Mode::BackIdle, 100 + R::AfterIdle, 100, 256, idle) == R::Cause::BackIdle);
        CHECK(idle.calls == 1);
        // The batch rule first: no load when it already publishes.
        CHECK(R::AfterCommit(R::Mode::BackIdle, 100 + 256, 100, 256, idle) == R::Cause::Batch);
        CHECK(idle.calls == 1);
    }
    // The back is busy (it waits elsewhere, or never waited): hold as batch does.
    {
        Load busy{90};
        CHECK(R::AfterCommit(R::Mode::BackIdle, 100 + 20, 100, 256, busy) == R::Cause::None);
        Load never{R::NotIdle};
        CHECK(R::AfterCommit(R::Mode::BackIdle, 100 + 20, 100, 256, never) == R::Cause::None);
    }
    // Right after a drain publish_every is 8: the batch rule publishes first.
    {
        Load idle{100};
        CHECK(R::AfterCommit(R::Mode::BackIdle, 100 + 8, 100, 8, idle) == R::Cause::Batch);
    }
    CHECK(R::CheckFrom(R::Mode::Batch, 256) == 256);
    CHECK(R::CheckFrom(R::Mode::BackIdle, 256) == R::AfterIdle);
    CHECK(R::CheckFrom(R::Mode::BackIdle, 8) == 8);
    CHECK(R::CheckFrom(R::Mode::BackIdle, 4) == 4);
}

TEST_CASE("RingPublish counters: publishes by cause and their words", "[ring-publish]") {
    R::Counters counters;
    R::Count(counters, R::Cause::Batch, 256);
    R::Count(counters, R::Cause::BackIdle, 9);
    R::Count(counters, R::Cause::BackIdle, 10);
    R::Count(counters, R::Cause::None, 3); // an explicit Publish
    CHECK(counters.batch.load() == 1);
    CHECK(counters.back_idle.load() == 2);
    CHECK(counters.explicit_publishes.load() == 1);
    CHECK(counters.words.load() == 278);
}

namespace {

// A model of GpuSplit's two-sided protocol with the real decision: the front's Commit and Publish (published store,
// back_waiting load, wake bump), the back's idle store, spin, back_waiting/wake/published sleep. Not production code:
// the same orderings, to show that the hint adds no lost wake-up and no unpublished word the back waits for.
struct Model {
    static constexpr std::uint64_t Words = 1 << 15;
    std::unique_ptr<std::uint64_t[]> ring = std::make_unique<std::uint64_t[]>(Words);
    std::atomic<std::uint64_t> published{};
    std::atomic<std::uint64_t> consumed{};
    std::atomic<std::uint64_t> back_idle_at{R::NotIdle};
    std::atomic<bool> back_waiting{};
    std::atomic<std::uint32_t> wake{};
    std::atomic<bool> stop{};
    std::uint64_t idle_publishes = 0;
    std::uint64_t mismatches = 0;

    void Publish(std::uint64_t& published_local, std::uint64_t write_position) {
        published_local = write_position;
        published.store(write_position, std::memory_order_seq_cst);
        if (back_waiting.load(std::memory_order_seq_cst)) {
            wake.fetch_add(1, std::memory_order_seq_cst);
            wake.notify_one();
        }
    }

    void Front(R::Mode mode) {
        std::uint64_t write_position = 0, published_local = 0;
        for (std::uint64_t i = 0; i < Words; ++i) {
            ring[write_position] = i ^ 0x5a5a; // the entry's words, before the publish that makes them visible
            ++write_position;
            if (write_position - published_local >= R::CheckFrom(mode, 256)) {
                const R::Cause cause = R::AfterCommit(mode, write_position, published_local, 256, [&] {
                    return back_idle_at.load(std::memory_order_relaxed);
                });
                if (cause != R::Cause::None) {
                    idle_publishes += cause == R::Cause::BackIdle ? 1 : 0;
                    Publish(published_local, write_position);
                }
            }
            if (i % 61 == 0) {
                std::this_thread::yield(); // let the back run dry now and then
            }
        }
        Publish(published_local, write_position); // the explicit publish at the end (a drain)
    }

    void Back() {
        std::uint64_t read_position = 0;
        while (read_position != Words && !stop.load(std::memory_order_relaxed)) {
            std::uint64_t available = published.load(std::memory_order_acquire);
            if (available == read_position) {
                back_idle_at.store(read_position, std::memory_order_relaxed);
                for (int spins = 0; spins < 64 && available == read_position; ++spins) {
                    available = published.load(std::memory_order_acquire);
                }
                if (available == read_position) {
                    back_waiting.store(true, std::memory_order_seq_cst);
                    const std::uint32_t seen = wake.load(std::memory_order_seq_cst);
                    available = published.load(std::memory_order_seq_cst);
                    if (available == read_position && !stop.load(std::memory_order_relaxed)) {
                        wake.wait(seen, std::memory_order_seq_cst);
                    }
                    back_waiting.store(false, std::memory_order_relaxed);
                    continue;
                }
            }
            for (; read_position != available; ++read_position) {
                mismatches += ring[read_position] != (read_position ^ 0x5a5a) ? 1 : 0;
            }
            consumed.store(read_position, std::memory_order_release);
        }
    }
};

} // namespace

TEST_CASE("RingPublish model: with either rule the back runs every word and never sleeps on a published one (TSan)",
          "[ring-publish]") {
    for (const R::Mode mode : {R::Mode::Batch, R::Mode::BackIdle}) {
        INFO("mode " << static_cast<int>(mode));
        Model model;
        std::thread back([&] { model.Back(); });
        if (mode == R::Mode::BackIdle) {
            // The back is idle at the published position 0 before the front writes its first word, so the hint
            // fires at the first check by construction, not by thread timing: nothing is published, so the back
            // cannot move off the position it reports.
            const auto idle_deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
            while (model.back_idle_at.load(std::memory_order_relaxed) != 0 &&
                   std::chrono::steady_clock::now() < idle_deadline) {
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
            CHECK(model.back_idle_at.load(std::memory_order_relaxed) == 0);
        }
        model.Front(mode);
        // A lost wake-up would leave the back asleep with everything published: give it ten seconds.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        while (model.consumed.load(std::memory_order_acquire) != Model::Words &&
               std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        const bool finished = model.consumed.load(std::memory_order_acquire) == Model::Words;
        model.stop.store(true);
        model.wake.fetch_add(1);
        model.wake.notify_one();
        back.join();
        CHECK(finished);
        CHECK(model.mismatches == 0);
        if (mode == R::Mode::Batch) {
            CHECK(model.idle_publishes == 0);
        } else {
            CHECK(model.idle_publishes > 0); // the hint ran: the back did wait at a published position
        }
    }
}

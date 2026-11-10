// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <array>
#include <deque>
#include <memory>
#include <vector>
#include <limits>
#include <map>
#include <numeric>
#include <thread>
#include <tuple>
#include <catch2/catch_test_macros.hpp>
#include "video_core/query_cache/sample_segments.h"

using namespace VideoCommon::Samples;
namespace {
using Key = std::tuple<size_t, uint64_t, size_t>;
struct Fixture {
    Ledger ledger;
    Totals totals;
    std::map<Key, uint64_t> values;
    uint64_t oracle{};
    void Slice(size_t bank, uint64_t generation, size_t slot, uint64_t value) {
        ledger.Begin(bank, generation, slot);
        values[{bank, generation, slot}] = value;
        oracle += value;
        ledger.Pause();
    }
    uint64_t Complete(Packet& packet) {
        return packet.absolute = totals.Complete(packet, [this](const Span& span, size_t i) {
            return values.at({span.bank, span.generation, span.first + i});
        });
    }
    void Done(Packet& packet) {
        Complete(packet);
        packet.gpu_done = true;
        packet.cpu_done = true;
        packet.published = true;
    }
    void Drain() {
        DrainPackets(ledger, [&] {
            for (auto& p : ledger.Packets()) Done(*p);
        }, [](Packet& p) { CHECK(p.Retirable()); });
    }
    void Prepare() {
        VideoCommon::Samples::Prepare(ledger, [&] { ledger.Pause(); },
                                     [&] { ledger.Seal(); }, [&] { Drain(); });
    }
};
}

TEST_CASE("Sample segments preserve recycled logical spans and endpoints", "[query-segments]") {
    Fixture f;
    f.Slice(1, 8, 255, 7);
    f.Slice(0, 9, 0, 11);
    f.Slice(3, 4, 2, 13); // a partially filled physical bank, not an implied full intermediate bank
    auto p = f.ledger.Seal(0);
    REQUIRE(p->spans.size() == 3);
    CHECK(p->spans[0].bank == 1);
    CHECK(p->spans[1].bank == 0);
    CHECK(p->spans[2].bank == 3);
    CHECK(p->spans[0].offset == 0);
    CHECK(p->spans[1].offset == 1);
    CHECK(p->spans[2].offset == 2);
    CHECK(p->ReportOffset() == 0);
    CHECK(f.Complete(*p) == 31);
    CHECK(f.ledger.Cursor() == 3);
    CHECK(f.ledger.Slices() == 0);
}

TEST_CASE("Sample reports freeze before tail and one slice adds carry", "[query-segments]") {
    Fixture f;
    f.Slice(3, 2, 12, 5);
    auto r1 = f.ledger.Seal(0);
    f.Slice(3, 2, 13, 17);
    auto tail = f.ledger.Seal();
    auto repeated = f.ledger.Seal(1);
    CHECK(f.Complete(*r1) == 5);
    CHECK(f.Complete(*tail) == 22);
    CHECK(f.Complete(*repeated) == 22);
    CHECK(r1->absolute == 5);
    f.Slice(0, 8, 0, 9);
    auto r2 = f.ledger.Seal(2);
    CHECK(f.Complete(*r2) == 31);
    CHECK(repeated->absolute == 22);
    CHECK(tail->count == 1);
    CHECK(repeated->count == 0);
}

TEST_CASE("Sample old epochs complete after reset without changing snapshots", "[query-segments]") {
    Fixture f;
    f.Slice(0, 1, 0, 40);
    f.Slice(0, 1, 1, 2);
    auto old = f.ledger.Seal(0);
    f.Slice(0, 1, 2, 777); // abandoned tail has no consumer
    f.ledger.Reset();
    auto zero = f.ledger.Seal(1);
    f.Slice(1, 1, 0, 3);
    auto current = f.ledger.Seal(2);
    CHECK(f.Complete(*old) == 42);
    CHECK(f.Complete(*zero) == 0);
    CHECK(f.Complete(*current) == 3);
    CHECK(old->absolute == 42);
    CHECK(old->epoch != current->epoch);
    CHECK(f.ledger.Cursor() == 4);
}

TEST_CASE("Sample partitions 256 257 2048 2049 agree with independent sum", "[query-segments]") {
    for (const auto n : {256U, 257U, 2048U, 2049U}) {
        for (const auto partition : {1U, 7U, 256U}) {
            Fixture f;
            for (size_t i = 0; i < n; ++i) {
                f.Prepare();
                f.Slice((i / 19) % 11, i / 209, i % 19, (i * 13) % 97 + 1);
                if ((i + 1) % partition == 0) f.ledger.Seal(i);
            }
            f.Prepare();
            auto last = f.ledger.Seal(n);
            for (auto& p : f.ledger.Packets()) f.Complete(*p);
            CHECK(last->absolute == f.oracle);
            CHECK(f.ledger.InFlight() <= MaxPackets);
            CHECK(last->count <= MaxSlices);
        }
    }
}

TEST_CASE("Sample pressure progresses without reports and across many epochs", "[query-segments]") {
    for (const bool reset : {false, true}) {
        Fixture f;
        size_t drains = 0;
        // Enough slices to fill the ring twice without a single report (256 slices per packet).
        for (size_t i = 0; i < 2 * MaxPackets * MaxSlices + 1000; ++i) {
            Prepare(f.ledger, [&] { f.ledger.Pause(); }, [&] { f.ledger.Seal(); }, [&] {
                ++drains;
                f.Drain();
            });
            f.Slice(i / 256 % 10, i / 2560, i % 256, 1);
            if (reset && i % 37 == 0) {
                f.ledger.Seal();
                f.ledger.Reset();
                f.oracle = 0;
            }
            REQUIRE(f.ledger.InFlight() <= MaxPackets);
        }
        CHECK(drains > 0);
        f.Prepare();
        auto last = f.ledger.Seal();
        for (auto& p : f.ledger.Packets()) f.Complete(*p);
        CHECK(last->absolute == f.oracle);
    }
}

TEST_CASE("Sample packet beyond the ring waits only after commit Pop and publication", "[query-segments]") {
    Fixture f;
    for (size_t i = 0; i < MaxPackets; ++i) {
        f.Slice(i, 1, 0, 5);
        f.ledger.Seal(i);
    }
    bool enqueued = false;
    bool submitted = false;
    bool popped = false;
    bool published = false;
    bool retained_before_publication = true;
    std::thread fencing;
    DrainPackets(f.ledger, [&] {
        enqueued = true;
        submitted = true;
        fencing = std::thread([&] {
            for (const auto& p : f.ledger.Packets()) {
                f.Complete(*p);
                p->gpu_done = true;
                p->cpu_done = true;
                retained_before_publication &= !p->Retirable();
            }
            popped = true;
            published = true;
            for (const auto& p : f.ledger.Packets()) {
                p->published.store(true, std::memory_order_release);
                p->published.notify_all();
            }
        });
    }, [&](Packet& p) {
        CHECK(enqueued);
        CHECK(submitted);
        // Join here also makes a broken "wait no-op" mutant fail deterministic assertions safely.
        fencing.join();
        p.published.wait(false, std::memory_order_acquire);
        CHECK(retained_before_publication);
        CHECK(popped);
        CHECK(published);
    });
    CHECK(f.ledger.InFlight() == 0);
    f.Slice(MaxPackets + 1, 1, 0, 7);
    auto next = f.ledger.Seal(MaxPackets + 1);
    CHECK(f.Complete(*next) == 5 * MaxPackets + 7);
}

TEST_CASE("Sample ring retains GPU CPU and publication consumers independently", "[query-segments]") {
    Ledger ledger;
    auto p = ledger.Seal(0);
    auto q = ledger.Seal(1);
    p->gpu_done = true;
    ledger.Retire();
    CHECK(ledger.InFlight() == 2);
    p->cpu_done = true;
    ledger.Retire();
    CHECK(ledger.InFlight() == 2);
    p->published = true;
    ledger.Retire();
    CHECK(ledger.InFlight() == 1);
    auto reused = ledger.Seal(2);
    CHECK(reused->buffer == p->buffer);
    CHECK(reused->buffer != q->buffer);
    CHECK_FALSE(q->Retirable());
}

TEST_CASE("Sample generation mismatch is an explicit refusal", "[query-segments]") {
    Span span{0, 4, 255, 1, 0};
    CHECK_NOTHROW(ValidateGeneration(span, 4));
    CHECK_THROWS_AS(ValidateGeneration(span, 5), std::logic_error);
}

TEST_CASE("Sample totals wrap u64 and repeated empty reports do not accumulate again", "[query-segments]") {
    Fixture f;
    f.Slice(0, 1, 0, UINT64_MAX - 2);
    auto a = f.ledger.Seal(0);
    f.Slice(0, 1, 1, 7);
    auto b = f.ledger.Seal(1);
    auto c = f.ledger.Seal(2);
    CHECK(f.Complete(*a) == UINT64_MAX - 2);
    CHECK(f.Complete(*b) == 4);
    CHECK(f.Complete(*c) == 4);
    CHECK(f.ledger.Slices() == 0);
}

TEST_CASE("Sample retirement requires all three completion phases", "[query-segments]") {
    for (unsigned mask = 0; mask < 7; ++mask) {
        Ledger ledger;
        auto p = ledger.Seal(0);
        p->cpu_done = (mask & 1) != 0;
        p->gpu_done = (mask & 2) != 0;
        p->published = (mask & 4) != 0;
        ledger.Retire();
        CHECK(ledger.InFlight() == 1);
        p->cpu_done = p->gpu_done = p->published = true;
        ledger.Retire();
        CHECK(ledger.InFlight() == 0);
    }
}

TEST_CASE("Sample full packet budget is drained before another reservation", "[query-segments]") {
    Fixture f;
    REQUIRE(MaxSlices == 256);
    REQUIRE(MaxPackets == 64);
    // One packet short of the ring: Prepare must not drain yet (7.5.29: drain exactly with the ring full).
    for (size_t i = 0; i + 1 < MaxPackets; ++i) {
        f.Slice(i, 1, 0, 1);
        f.ledger.Seal(i);
    }
    f.Prepare();
    REQUIRE(f.ledger.InFlight() == MaxPackets - 1);
    f.Slice(MaxPackets - 1, 1, 0, 1);
    f.ledger.Seal(MaxPackets - 1);
    REQUIRE(f.ledger.InFlight() == MaxPackets);
    f.Prepare();
    REQUIRE(f.ledger.InFlight() == 0);
    CHECK(f.ledger.Slices() == 0);
    f.Slice(MaxPackets, 1, 0, 2);
    auto p = f.ledger.Seal(MaxPackets);
    CHECK(f.Complete(*p) == MaxPackets + 2);
}

TEST_CASE("Sample ring slots go back only after the three conditions and are reused", "[query-segments]") {
    {
        // With room left in the ring: CPU and GPU done, not yet published. The slot is still the packet's.
        Ledger partial;
        const auto held = partial.Seal(0);
        held->cpu_done = held->gpu_done = true;
        partial.Retire();
        REQUIRE(partial.InFlight() == 1);
        const auto other = partial.Seal(1);
        CHECK(other->buffer != held->buffer);
    }
    Ledger ledger;
    std::vector<std::shared_ptr<Packet>> packets;
    for (size_t i = 0; i < MaxPackets; ++i) packets.push_back(ledger.Seal(i));
    // 64 in flight: every slot owned once.
    std::array<bool, MaxPackets> seen{};
    for (const auto& p : packets) {
        REQUIRE(p->buffer < MaxPackets);
        CHECK_FALSE(seen[p->buffer]);
        seen[p->buffer] = true;
    }
    CHECK_THROWS_AS(ledger.Seal(MaxPackets), std::logic_error);
    // The second packet finishes everything, the first nothing: retirement is in order, nothing is freed.
    packets[1]->cpu_done = packets[1]->gpu_done = packets[1]->published = true;
    ledger.Retire();
    CHECK(ledger.InFlight() == MaxPackets);
    // The first has cpu and gpu done but is not published: its slot is not free.
    packets[0]->cpu_done = packets[0]->gpu_done = true;
    ledger.Retire();
    CHECK(ledger.InFlight() == MaxPackets);
    CHECK_THROWS_AS(ledger.Seal(MaxPackets), std::logic_error);
    packets[0]->published = true;
    ledger.Retire();
    // Both left, in order; their slots are the lowest free ones, reused.
    CHECK(ledger.InFlight() == MaxPackets - 2);
    // A refusal is caught and asserted as an empty result: a leaked slot must fail an assertion, not escape.
    const auto try_seal = [&](size_t report) -> std::shared_ptr<Packet> {
        try { return ledger.Seal(report); } catch (const std::logic_error&) { return nullptr; }
    };
    const auto a = try_seal(MaxPackets);
    REQUIRE(a);
    const auto b = try_seal(MaxPackets + 1);
    REQUIRE(b);
    CHECK(a->buffer == packets[0]->buffer);
    CHECK(b->buffer == packets[1]->buffer);
}

TEST_CASE("Sample in-flight packets never share a ring slot across many seals and retirements", "[query-segments]") {
    Ledger ledger;
    std::deque<std::shared_ptr<Packet>> live;
    size_t state = 12345;
    const auto next = [&] { return state = state * 6364136223846793005ULL + 1442695040888963407ULL; };
    for (size_t i = 0; i < 20000; ++i) {
        ledger.Retire();
        if (ledger.InFlight() == MaxPackets) {
            // Finish a random subset, out of order: only a finished head retires.
            for (auto& p : ledger.Packets()) {
                if ((next() >> 33) % 3 == 0) p->cpu_done = p->gpu_done = p->published = true;
            }
            ledger.Retire();
            if (ledger.InFlight() == MaxPackets) {
                for (auto& p : ledger.Packets()) p->cpu_done = p->gpu_done = p->published = true;
                ledger.Retire();
            }
        }
        ledger.Begin(0, 1, i % MaxSlices);
        ledger.Pause();
        std::shared_ptr<Packet> sealed;
        try { sealed = ledger.Seal(i); } catch (const std::logic_error&) {}
        REQUIRE(sealed);
        std::array<bool, MaxPackets> owned{};
        for (const auto& p : ledger.Packets()) {
            REQUIRE(p->buffer < MaxPackets);
            REQUIRE_FALSE(owned[p->buffer]);
            owned[p->buffer] = true;
        }
    }
}

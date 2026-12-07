// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <functional>
#include <deque>
#include <memory>
#include <vector>
#include <limits>
#include <map>
#include <stdexcept>
#include <numeric>
#include <thread>
#include <tuple>
#include <catch2/catch_test_macros.hpp>
#include "video_core/query_cache/sample_segments.h"
#include "tests/video_core/query_segments_cases.h"
#include "video_core/renderer_vulkan/query_value_copy.h"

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
        // A packet whose steps do not line up with its spans is refused by Totals::Complete (7.5.47); here it is a failed
        // check, never an exception that leaves the case.
        try {
            return packet.absolute = totals.Complete(packet, [this](const Span& span, size_t i) {
                return values.at({span.bank, span.generation, span.first + i});
            });
        } catch (const std::logic_error& error) {
            INFO(error.what());
            CHECK(false); // an assertion failure, as every other check of the case
            return 0;
        }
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
    // The report sits after the three slices of the packet: it reads the entry at position 3.
    REQUIRE(p->reports.size() == 1);
    CHECK(p->reports[0].slices == 3);
    CHECK(p->reports[0].ReportOffset() == 3 * sizeof(uint64_t));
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
    REQUIRE(MaxSlices == 960);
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

// ---- Inventory 7.5.32: the report does not seal; it takes its place in a packet when something seals the tail.

namespace {
bool TryRegister(Ledger& ledger, size_t query, const std::function<void()>& checkpoint, const std::function<void()>& drain,
                 uint64_t address = 0, size_t width = 8) {
    try {
        PrepareReport(ledger, address, width, [&] { ledger.Pause(); }, checkpoint, drain);
        ledger.AddReport(query, address, width);
        return true;
    } catch (const std::logic_error&) {
        return false;
    }
}
// ResetTail with a refusal of the ledger turned into an outcome that no check expects (never an escaped exception).
template <typename Checkpoint, typename Drain>
ResetOutcome TryResetTail(Ledger& ledger, Checkpoint&& checkpoint, Drain&& drain) {
    try {
        return ResetTail(ledger, [&] { ledger.Pause(); }, checkpoint, drain);
    } catch (const std::logic_error&) {
        return static_cast<ResetOutcome>(-1);
    }
}
bool TryReset(Ledger& ledger) {
    try {
        ledger.Reset();
        return true;
    } catch (const std::logic_error&) {
        return false;
    }
}
} // namespace

TEST_CASE("Sample reports take the total after the slices before them", "[query-segments]") {
    Fixture f;
    f.ledger.Reset(); // the first packet opens an epoch
    f.ledger.AddReport(100);          // position 0 of an empty tail: zero
    f.Slice(0, 1, 0, 3);
    f.ledger.AddReport(101);          // after 1 slice
    f.ledger.AddReport(102);          // two reports with no draw between them
    f.Slice(0, 1, 1, 5);
    f.Slice(0, 1, 2, 7);
    f.ledger.AddReport(103);          // after 3 slices: the end of the packet
    auto first = f.ledger.Seal();
    REQUIRE(first->reports.size() == 4);
    CHECK(first->count == 3);
    CHECK(f.Complete(*first) == 15);
    CHECK(first->reports[0].absolute == 0);
    CHECK(first->reports[1].absolute == 3);
    CHECK(first->reports[2].absolute == 3);
    CHECK(first->reports[3].absolute == 15);
    CHECK(first->reports[0].slices == 0);
    CHECK(first->reports[2].slices == 1);
    CHECK(first->reports[3].ReportOffset() == 24);
    // The next packet of the epoch enters with the carry: an empty report reads it, and the next one adds a slice.
    f.ledger.AddReport(200);
    f.Slice(0, 1, 3, 4);
    f.ledger.AddReport(201);
    auto second = f.ledger.Seal();
    CHECK(f.Complete(*second) == 19);
    REQUIRE(second->reports.size() == 2);
    CHECK(second->reports[0].absolute == 15);
    CHECK(second->reports[0].slices == 0);
    CHECK(second->reports[1].absolute == 19);
    // A packet with only empty reports (zero slices) reads the carry too, and the end is the carry.
    f.ledger.AddReport(300);
    auto empty = f.ledger.Seal();
    CHECK(empty->count == 0);
    CHECK(f.Complete(*empty) == 19);
    CHECK(empty->reports.at(0).absolute == 19);
}

TEST_CASE("Sample N reports in one packet equal N packets of one report", "[query-segments]") {
    for (const unsigned seed : {1U, 2U, 3U}) {
        Fixture many, one;
        many.ledger.Reset();
        one.ledger.Reset();
        std::vector<uint64_t> got, oracle;
        const auto finish = [&](Fixture& f, std::vector<uint64_t>& out) {
            for (auto& p : f.ledger.Packets()) {
                f.Complete(*p);
                for (const auto& r : p->reports) out.push_back(r.absolute);
                p->cpu_done = p->gpu_done = p->published = true;
            }
            f.ledger.Retire();
        };
        size_t state = seed * 7919, query = 0, slot = 0;
        const auto next = [&] { return state = state * 6364136223846793005ULL + 1442695040888963407ULL; };
        for (size_t step = 0; step < 3000; ++step) {
            if ((next() >> 40) % 3 != 0) {
                if (slot == MaxSlices) { // the pressure of a full tail seals, as Prepare does, and the epoch goes on
                    many.ledger.Seal();
                    finish(many, got);
                    slot = 0;
                }
                const uint64_t value = (next() >> 33) % 1000;
                many.Slice(0, seed, slot, value);
                one.Slice(0, seed, slot, value);
                ++slot;
                if (slot == 1 && step % 97 == 0) { // some slices also sealed into a packet of their own on the old side
                    CHECK(one.ledger.Seal()->reports.empty());
                    finish(one, oracle);
                }
            } else {
                many.ledger.AddReport(query);
                one.ledger.Seal(query);
                finish(one, oracle);
                ++query;
            }
        }
        many.ledger.Seal();
        finish(many, got);
        REQUIRE(got.size() == query);
        REQUIRE(oracle.size() == query);
        CHECK(got == oracle);
        CHECK(query > 500);
    }
}

TEST_CASE("Sample report positions run from zero to a full packet of 256 slices", "[query-segments]") {
    Fixture f;
    f.ledger.Reset();
    uint64_t running = 0;
    std::vector<uint64_t> expected;
    f.ledger.AddReport(0);
    expected.push_back(0);
    for (size_t i = 0; i < MaxSlices; ++i) {
        f.Slice(i / 256, 1, i % 256, i + 1);
        running += i + 1;
        f.ledger.AddReport(i + 1);
        expected.push_back(running);
    }
    REQUIRE(f.ledger.TailReports() == MaxReports);
    REQUIRE(f.ledger.ReportsFull());
    auto p = f.ledger.Seal();
    CHECK(p->count == MaxSlices);
    REQUIRE(p->reports.size() == MaxReports);
    CHECK(f.Complete(*p) == running);
    for (size_t k = 0; k < MaxReports; ++k) {
        CHECK(p->reports[k].slices == k);
        CHECK(p->reports[k].absolute == expected[k]);
    }
}

TEST_CASE("Sample the report after the budget seals the full tail first", "[query-segments]") {
    Fixture f;
    f.ledger.Reset();
    size_t sealed = 0, drained = 0;
    const auto checkpoint = [&] { f.ledger.Seal(); ++sealed; };
    const auto drain = [&] { ++drained; f.Drain(); };
    for (size_t i = 0; i < MaxReports; ++i) {
        REQUIRE(TryRegister(f.ledger, i, checkpoint, drain));
        CHECK(sealed == 0); // up to MaxReports, no report seals
    }
    CHECK(f.ledger.TailReports() == MaxReports);
    // The 258th report: the tail is full, so it seals first, and then joins the new tail. The ring has room.
    REQUIRE(TryRegister(f.ledger, MaxReports, checkpoint, drain));
    CHECK(sealed == 1);
    CHECK(drained == 0);
    CHECK(f.ledger.TailReports() == 1);
    REQUIRE(f.ledger.Packets().size() == 1);
    CHECK(f.ledger.Packets().front()->reports.size() == MaxReports);
}

// 7.5-B7: the place of the report is reserved before it is accepted. A full ring is drained first.
TEST_CASE("Sample a report drains a full ring before it is registered", "[query-segments]") {
    Fixture f;
    f.ledger.Reset();
    for (size_t i = 0; i < MaxPackets; ++i) {
        f.Slice(i, 1, 0, 1);
        f.ledger.Seal();
    }
    REQUIRE(f.ledger.InFlight() == MaxPackets);
    size_t sealed = 0, drained = 0;
    const auto checkpoint = [&] { f.ledger.Seal(); ++sealed; };
    const auto drain = [&] { ++drained; f.Drain(); };
    REQUIRE(TryRegister(f.ledger, 1, checkpoint, drain));
    CHECK(drained == 1);          // before the report, not after
    CHECK(sealed == 0);
    CHECK(f.ledger.InFlight() < MaxPackets); // the invariant: a tail with a report has a free slot
    CHECK(f.ledger.TailHasReport());
    // The synchronization that follows seals it, and the value is the epoch total.
    bool refused = false;
    try {
        Presync(f.ledger, [&] { f.ledger.Pause(); }, [&] { f.ledger.Seal(); });
    } catch (const std::logic_error&) {
        refused = true; // a report that did not reserve its place meets the invariant here
    }
    REQUIRE_FALSE(refused);
    REQUIRE(f.ledger.Packets().size() == 1);
    CHECK(f.Complete(*f.ledger.Packets().front()) == MaxPackets);
    CHECK(f.ledger.Packets().front()->reports.at(0).absolute == MaxPackets);
}

TEST_CASE("Sample a full report list sealed into the last free slot reserves the next one", "[query-segments]") {
    Fixture f;
    f.ledger.Reset();
    for (size_t i = 0; i + 1 < MaxPackets; ++i) {
        f.Slice(i, 1, 0, 1);
        f.ledger.Seal();
    }
    size_t sealed = 0, drained = 0;
    const auto checkpoint = [&] { f.ledger.Seal(); ++sealed; };
    const auto drain = [&] { ++drained; f.Drain(); };
    for (size_t i = 0; i < MaxReports; ++i) REQUIRE(TryRegister(f.ledger, i, checkpoint, drain));
    REQUIRE(f.ledger.InFlight() == MaxPackets - 1);
    CHECK(drained == 0);
    // The next report seals the full list into the last slot, which fills the ring: it drains before registering.
    REQUIRE(TryRegister(f.ledger, 9000, checkpoint, drain));
    CHECK(sealed == 1);
    CHECK(drained == 1);
    CHECK(f.ledger.TailReports() == 1);
    CHECK(f.ledger.InFlight() < MaxPackets);
}

TEST_CASE("Sample a report ends the active slice before it registers", "[query-segments]") {
    Ledger ledger;
    ledger.Begin(0, 1, 0);
    REQUIRE(ledger.Active());
    // A slice still open: AddReport alone refuses, and PrepareReport pauses first.
    CHECK_THROWS_AS(ledger.AddReport(1), std::logic_error);
    REQUIRE(TryRegister(ledger, 1, [&] { ledger.Seal(); }, [] {}));
    CHECK_FALSE(ledger.Active());
    CHECK(ledger.TailReports() == 1);
    // The report sits after the slice that was open.
    auto p = ledger.Seal();
    CHECK(p->reports.at(0).slices == 1);
}

// Inventory 7.5.47: a Reset after a report is a zeroing step of the packet, not a seal. The scripts and the values each
// report must publish are in query_segments_cases.h (the table of 7.5.47, written by hand from the recurrence), and
// tools/query-segments-harness/gpu.cpp runs the same ones through the production GLSL.
TEST_CASE("Sample a Reset after a report is a zeroing step and the reports on both sides read their own entry", "[query-segments]") {
    for (const auto& scenario : QuerySegmentsCases::Scenarios()) {
        INFO(scenario.name);
        const auto result = QuerySegmentsCases::Execute(scenario);
        REQUIRE(result.packets.size() == scenario.packets);
        size_t zeroings = 0, sealed_by_reset = 0;
        for (const auto& packet : result.packets) {
            for (const auto word : packet->zero) zeroings += static_cast<size_t>(std::popcount(word));
        }
        for (const auto outcome : result.resets) sealed_by_reset += outcome == ResetOutcome::Sealed;
        CHECK(zeroings == scenario.zeroings);
        CHECK(sealed_by_reset == scenario.sealed_by_reset);
        Totals totals;
        std::map<size_t, uint64_t> published;
        uint64_t carry = 0;
        for (const auto& packet : result.packets) {
            try {
                carry = packet->absolute = totals.Complete(*packet, [&](const Span& span, size_t i) {
                    return result.source.at({span.bank, span.generation, span.first + i});
                });
            } catch (const std::logic_error& error) {
                INFO(error.what());
                CHECK(false); // a plain assertion failure, as every other check of the case
            }
            for (const auto& report : packet->reports) published[report.query] = report.absolute;
        }
        CHECK(published == scenario.expected);
        CHECK(carry == scenario.carry_out);
    }
}

TEST_CASE("Sample a Reset with a tail without a report discards it and a repeated Reset spends no second step", "[query-segments]") {
    Fixture f;
    f.ledger.Reset();
    size_t sealed = 0, drained = 0;
    const auto checkpoint = [&] { f.ledger.Seal(); ++sealed; };
    const auto drain = [&] { ++drained; };
    // Without any draw, and with draws but no report: the caller discards, nothing seals, nothing is zeroed.
    CHECK(TryResetTail(f.ledger, checkpoint, drain) == ResetOutcome::Discard);
    f.Slice(0, 1, 0, 9);
    CHECK(TryResetTail(f.ledger, checkpoint, drain) == ResetOutcome::Discard);
    CHECK(sealed == 0);
    CHECK(drained == 0);
    CHECK(f.ledger.Slices() == 1);
    REQUIRE(TryReset(f.ledger));
    CHECK(f.ledger.Slices() == 0);
    // A Reset that finds reports unsealed is refused by the epoch change, never silent.
    f.ledger.AddReport(1);
    CHECK_FALSE(TryReset(f.ledger));
    // With a report: a zeroing step, once. The second Reset finds it and does nothing.
    CHECK(TryResetTail(f.ledger, checkpoint, drain) == ResetOutcome::Zeroed);
    CHECK(f.ledger.Slices() == 1);
    CHECK(f.ledger.LastStepIsZeroing());
    CHECK(TryResetTail(f.ledger, checkpoint, drain) == ResetOutcome::AlreadyZero);
    CHECK(f.ledger.Slices() == 1);
    CHECK(sealed == 0);
    CHECK(drained == 0);
    // A slice after the zeroing makes the next Reset a new step.
    f.Slice(0, 1, 1, 4);
    CHECK_FALSE(f.ledger.LastStepIsZeroing());
    CHECK(TryResetTail(f.ledger, checkpoint, drain) == ResetOutcome::Zeroed);
    CHECK(f.ledger.Slices() == 3);
}

TEST_CASE("Sample a zeroing does not seal, drain or change the epoch, even with packets in flight", "[query-segments]") {
    Fixture f;
    f.ledger.Reset();
    f.Slice(0, 1, 0, 3);
    auto first = f.ledger.Seal(0);
    f.Slice(0, 1, 1, 4);
    f.ledger.AddReport(1);
    size_t drained = 0;
    CHECK(TryResetTail(f.ledger, [&] { f.ledger.Seal(); }, [&] { ++drained; f.Drain(); }) == ResetOutcome::Zeroed);
    CHECK(drained == 0);
    REQUIRE(f.ledger.InFlight() == 1); // nothing sealed: the rest of the case builds on the open tail
    f.Slice(0, 1, 2, 5);
    f.ledger.AddReport(2);
    auto second = f.ledger.Seal();
    CHECK(second->epoch == first->epoch); // the epoch is the same: the zeroing is internal to the packet
    f.Complete(*first);
    f.Complete(*second);
    // Carry 3, slice 4 (7), report 1 reads it, zeroing, slice 5, report 2: 5, and the packet leaves with 5.
    CHECK(second->reports.at(0).absolute == 7);
    CHECK(second->reports.at(1).absolute == 5);
    CHECK(second->absolute == 5);
    CHECK(second->count == 3);
}

// 7.5-D11, kept as a defence: the packet at its 256 steps seals on a Reset (SealReportsForReset), the drain that makes room
// runs a fence commit, and the commit can seal the tail itself. With 7.5-B7 a tail with a report and a full ring cannot
// arise, so the state is built here by hand, with the fencing thread freeing a slot between the helper's look at the ring
// and the commit. (A tail of 256 steps with the ring full cannot be built: a slice is refused with the ring full.)
TEST_CASE("Sample a Reset whose drain seals the tail does not seal it twice", "[query-segments]") {
    Fixture f;
    f.ledger.Reset();
    for (size_t i = 0; i < MaxPackets; ++i) {
        f.Slice(i, 1, 0, 1);
        f.ledger.Seal(i);
    }
    REQUIRE(f.ledger.InFlight() == MaxPackets);
    f.ledger.AddReport(500); // constructed by hand: production never registers a report with the ring full
    size_t sealed_by_helper = 0, sealed_by_commit = 0, drained = 0;
    const auto checkpoint = [&] { f.ledger.Seal(); ++sealed_by_helper; };
    bool refused = false; // a seal into the full ring is refused: the helper must drain first
    try {
        SealReportsForReset(f.ledger, [&] { f.ledger.Pause(); }, checkpoint, [&] {
            ++drained;
            // The commit of the drain's fence: its synchronization is the production Presync. The fencing thread
            // has published the oldest packet, so a slot is free and the commit seals the tail.
            f.Done(*f.ledger.Packets().front());
            Presync(f.ledger, [&] { f.ledger.Pause(); }, [&] { f.ledger.Seal(); ++sealed_by_commit; });
            f.Drain();
        });
    } catch (const std::logic_error&) {
        refused = true;
    }
    REQUIRE_FALSE(refused);
    CHECK(drained == 1);
    CHECK(sealed_by_commit == 1);
    CHECK(sealed_by_helper == 0);
    CHECK(f.ledger.TailReports() == 0);
    REQUIRE(TryReset(f.ledger));
}

TEST_CASE("Sample a Reset at 256 steps with a ring that has room seals once and a tail already zeroed asks nothing", "[query-segments]") {
    Fixture f;
    f.ledger.Reset();
    for (size_t i = 0; i < MaxSlices; ++i) f.Slice(0, 1, i, 1);
    f.ledger.AddReport(1);
    size_t sealed = 0, drained = 0;
    CHECK(TryResetTail(f.ledger, [&] { f.ledger.Seal(); ++sealed; }, [&] { ++drained; }) == ResetOutcome::Sealed);
    CHECK(sealed == 1);
    CHECK(drained == 0);
    REQUIRE(f.ledger.Slices() == 0); // the tail went with the seal: the next steps are built on an empty one
    // 255 slices, a report and a zeroing take the 256 steps; the last one being a zeroing, the next Reset needs nothing,
    // even though there is no room for another step.
    for (size_t i = 0; i < MaxSlices - 1; ++i) f.Slice(0, 1, i, 1);
    f.ledger.AddReport(2);
    CHECK(TryResetTail(f.ledger, [&] { f.ledger.Seal(); ++sealed; }, [&] { ++drained; }) == ResetOutcome::Zeroed);
    REQUIRE(f.ledger.Slices() == MaxSlices);
    CHECK(TryResetTail(f.ledger, [&] { f.ledger.Seal(); ++sealed; }, [&] { ++drained; }) == ResetOutcome::AlreadyZero);
    CHECK(sealed == 1);
    CHECK(drained == 0);
}

TEST_CASE("Sample a span runs across a zeroing on packed input and the zeroing mask belongs to its packet", "[query-segments]") {
    Fixture f;
    f.ledger.Reset();
    // Contiguous slots of one bank, a zeroing between them: one span, since the zeroing takes a step but no sample.
    f.Slice(0, 1, 0, 1);
    f.Slice(0, 1, 1, 2);
    f.ledger.AddReport(1);
    REQUIRE(TryResetTail(f.ledger, [&] { f.ledger.Seal(); }, [] {}) == ResetOutcome::Zeroed);
    f.Slice(0, 1, 2, 4);
    f.Slice(0, 1, 3, 8);
    auto zeroed = f.ledger.Seal(2);
    REQUIRE(zeroed->spans.size() == 1);
    CHECK(zeroed->spans[0].offset == 0);
    CHECK(zeroed->spans[0].count == 4);
    CHECK(zeroed->count == 5);
    CHECK(zeroed->IsZeroing(2));
    for (size_t step = 0; step < MaxSlices; ++step) CHECK(zeroed->IsZeroing(step) == (step == 2));
    // The next packet starts clean: the tail's mask went with the seal.
    f.Slice(0, 1, 4, 16);
    auto plain = f.ledger.Seal(3);
    for (const auto word : plain->zero) CHECK(word == 0);
    f.Complete(*zeroed);
    f.Complete(*plain);
    CHECK(zeroed->reports.at(0).absolute == 3);
    CHECK(zeroed->reports.at(1).absolute == 12); // after the zeroing: 4 + 8
    CHECK(zeroed->absolute == 12);
    CHECK(plain->reports.at(0).absolute == 28);
    // Slots that are not contiguous still split the span: the second one starts at the next sample, not at the step
    // (one slice and one zeroing come first, so the step would be 2).
    f.ledger.Reset();
    f.Slice(0, 1, 5, 1);
    f.ledger.AddReport(4);
    REQUIRE(TryResetTail(f.ledger, [&] { f.ledger.Seal(); }, [] {}) == ResetOutcome::Zeroed);
    f.Slice(2, 1, 0, 32);
    auto split = f.ledger.Seal(5);
    REQUIRE(split->spans.size() == 2);
    CHECK(split->spans[1].offset == 1);
    CHECK(split->count == 3);
    f.Complete(*split);
    CHECK(split->reports.at(0).absolute == 1);
    CHECK(split->reports.at(1).absolute == 32);
    // A zeroing needs a report on the tail, room, and no active slice: otherwise it is a defect, never silent.
    Fixture g;
    g.ledger.Reset();
    CHECK_THROWS_AS(g.ledger.AddZeroing(), std::logic_error);
    g.ledger.Begin(0, 1, 0);
    g.ledger.Pause();
    CHECK_THROWS_AS(g.ledger.AddZeroing(), std::logic_error);
    g.ledger.AddReport(1);
    g.ledger.Begin(0, 1, 1);
    CHECK_THROWS_AS(g.ledger.AddZeroing(), std::logic_error);
}

// The packet with the mask empty is the path of before the zeroing: the same values and the same carry, between packets
// too (7.5-D18). The sum is the independent oracle; the partitions of the other cases cover the rest.
TEST_CASE("Sample packets without a zeroing keep the values and the carry of the path of before", "[query-segments]") {
    Fixture f;
    f.ledger.Reset();
    uint64_t expected = 0;
    std::vector<std::shared_ptr<Packet>> packets;
    for (size_t packet = 0; packet < 5; ++packet) {
        for (size_t i = 0; i < 7 + packet * 40; ++i) {
            f.Prepare();
            f.Slice(packet, 1, i, packet + i + 1);
            expected += packet + i + 1;
        }
        packets.push_back(f.ledger.Seal(packet));
    }
    for (auto& p : f.ledger.Packets()) f.Complete(*p);
    for (const auto& p : packets) {
        for (const auto word : p->zero) CHECK(word == 0);
    }
    CHECK(f.totals.Complete(*f.ledger.Seal(99), [](const Span&, size_t) { return uint64_t{0}; }) == expected);
}

TEST_CASE("Sample a packet with zeroing steps is retired only after the three completions", "[query-segments]") {
    Fixture f;
    f.ledger.Reset();
    f.Slice(0, 1, 0, 5);
    f.ledger.AddReport(1);
    REQUIRE(TryResetTail(f.ledger, [&] { f.ledger.Seal(); }, [] {}) == ResetOutcome::Zeroed);
    f.Slice(0, 1, 1, 7);
    auto packet = f.ledger.Seal(2);
    f.Complete(*packet);
    packet->gpu_done = true;
    packet->cpu_done = true;
    // The publication of the report is later than the completion: the slot stays taken, as for a packet without zeroing.
    f.ledger.Retire();
    CHECK(f.ledger.InFlight() == 1);
    CHECK(packet->reports.at(0).absolute == 5);
    CHECK(packet->reports.at(1).absolute == 7);
    packet->published = true;
    f.ledger.Retire();
    CHECK(f.ledger.InFlight() == 0);
}

TEST_CASE("Sample synchronization seals only a tail with a report and refuses a full ring", "[query-segments]") {
    Fixture f;
    f.ledger.Reset();
    size_t sealed = 0;
    const auto seal = [&] { f.ledger.Seal(); ++sealed; };
    // A tail with slices and no report stays open, and is not work.
    f.Slice(0, 1, 0, 1);
    CHECK_FALSE(SyncPending(f.ledger, false));
    CHECK_FALSE(FlushPending(f.ledger, false));
    Presync(f.ledger, [&] { f.ledger.Pause(); }, seal);
    CHECK(sealed == 0);
    CHECK(f.ledger.Slices() == 1);
    // A report on the tail is work for both predicates, asked before the commit, and the synchronization seals it.
    f.ledger.AddReport(1);
    CHECK(SyncPending(f.ledger, false));
    CHECK(FlushPending(f.ledger, false));
    Presync(f.ledger, [&] { f.ledger.Pause(); }, seal);
    CHECK(sealed == 1);
    CHECK_FALSE(f.ledger.TailHasReport());
    // A sealed packet not yet pushed is work too, tail or not.
    CHECK(SyncPending(f.ledger, true));
    CHECK(FlushPending(f.ledger, true));
    // 7.5-B7: a report with the ring full is a defect, refused and not skipped. The tail keeps the report.
    Fixture g;
    g.ledger.Reset();
    for (size_t i = 0; i < MaxPackets; ++i) g.ledger.Seal(i);
    g.ledger.AddReport(9); // by hand: PrepareReport would have drained first
    size_t attempts = 0;
    CHECK_THROWS_AS(Presync(g.ledger, [&] { g.ledger.Pause(); }, [&] { ++attempts; g.ledger.Seal(); }), std::logic_error);
    CHECK(attempts == 0);
    CHECK(g.ledger.TailHasReport());
    CHECK(g.ledger.InFlight() == MaxPackets);
}

TEST_CASE("Sample report writes skip rewritten and invalidated reports and keep the later of one region", "[query-segments]") {
    Ledger ledger;
    // Regions: 0:A/8 1:B/8 2:A/8 3:C/8 4:B/8 5:A/8, and 6:A/4 (a different width at the same address is another region).
    const std::array<std::pair<uint64_t, size_t>, 7> region{{{0xA0, 8}, {0xB0, 8}, {0xA0, 8}, {0xC0, 8}, {0xB0, 8}, {0xA0, 8}, {0xA0, 4}}};
    for (size_t i = 0; i < 7; ++i) ledger.AddReport(i, region[i].first, region[i].second);
    auto packet = ledger.Seal();
    // Skipped (rewritten or invalidated): 4.
    const auto selected = ReportsToSync(*packet, [](const Report& r) { return r.query == 4; });
    REQUIRE(selected.size() == 6);
    std::map<size_t, bool> write;
    for (const auto& s : selected) write[s.report->query] = s.write;
    CHECK_FALSE(write.contains(4));
    CHECK_FALSE(write.at(0)); // covered by 2 and 5
    CHECK(write.at(1));       // 4 is skipped, so 1 is the last report of B
    CHECK_FALSE(write.at(2)); // covered by 5
    CHECK(write.at(3));
    CHECK(write.at(5));
    CHECK(write.at(6));       // the same address with another width is another region
    std::map<std::pair<uint64_t, size_t>, int> destinations;
    for (const auto& s : selected) if (s.write) ++destinations[{s.report->address, s.report->width}];
    for (const auto& [r, n] : destinations) CHECK(n == 1);
}

namespace {
struct Write { uint64_t address; size_t width; uint64_t value; bool skipped{}; };
// The memory a sequence of reports leaves, applied one by one in order: the oracle. Byte 0xEE is the sentinel.
std::map<uint64_t, uint8_t> ApplyOneByOne(const std::vector<Write>& writes, const std::map<uint64_t, uint8_t>& initial) {
    auto memory = initial;
    for (const auto& w : writes) {
        if (w.skipped) continue;
        for (size_t i = 0; i < w.width; ++i) memory[w.address + i] = static_cast<uint8_t>(w.value >> (8 * i));
    }
    return memory;
}
struct Run {
    std::map<uint64_t, uint8_t> memory;
    size_t packets{};
    bool regions_disjoint{true};
};
// The production path: PrepareReport registers each report, a synchronization seals, and each packet applies the
// writes ReportsToSync selects, as one copy command. The value of a report is the oracle total at its registration.
Run RunProduction(const std::vector<Write>& writes, const std::map<uint64_t, uint8_t>& initial) {
    Fixture f;
    f.ledger.Reset();
    Run run;
    run.memory = initial;
    size_t query = 0;
    std::map<size_t, const Write*> by_query;
    const auto apply_packet = [&](Packet& packet) {
        f.Complete(packet);
        const auto selected = ReportsToSync(packet, [&](const Report& r) { return by_query.at(r.query)->skipped; });
        std::vector<const Report*> written;
        for (const auto& sel : selected) {
            if (!sel.write) continue;
            for (const auto* other : written) {
                if (other->Overlaps(sel.report->address, sel.report->width)) run.regions_disjoint = false;
            }
            written.push_back(sel.report);
        }
        for (const auto* r : written) {
            const auto* w = by_query.at(r->query);
            for (size_t i = 0; i < r->width; ++i) run.memory[r->address + i] = static_cast<uint8_t>(w->value >> (8 * i));
        }
        ++run.packets;
    };
    const auto checkpoint = [&] {
        auto packet = f.ledger.Seal();
        apply_packet(*packet);
        packet->cpu_done = packet->gpu_done = packet->published = true;
        f.ledger.Retire();
    };
    for (const auto& w : writes) {
        by_query[query] = &w;
        REQUIRE(TryRegister(f.ledger, query, checkpoint, [&] { f.Drain(); }, w.address, w.width));
        ++query;
    }
    if (f.ledger.TailHasReport()) checkpoint();
    return run;
}
} // namespace

// 7.5-B8: a report whose region crosses, without being identical to, one on the tail seals the tail first.
TEST_CASE("Sample reports with crossing destination regions never share a packet", "[query-segments]") {
    constexpr uint64_t A = 0x1000;
    struct Case { const char* name; std::vector<Write> writes; size_t packets; };
    const std::vector<Case> cases{
        {"identical regions: one packet, one write", {{A, 8, 1}, {A, 8, 2}, {A, 8, 3}}, 1},
        {"disjoint regions: one packet", {{A, 8, 1}, {A + 8, 8, 2}, {A + 16, 8, 3}}, 1},
        {"A and A+4 of 8 bytes: two packets", {{A, 8, 0x1111111111111111ULL}, {A + 4, 8, 0x2222222222222222ULL}}, 2},
        {"A of 8 bytes and A+4 of 4: two packets", {{A, 8, 0x1111111111111111ULL}, {A + 4, 4, 0x22222222ULL}}, 2},
        {"A of 4 bytes and A+4 of 4: they do not cross, one packet", {{A, 4, 0x11111111ULL}, {A + 4, 4, 0x22222222ULL}}, 1},
        {"chain A, A+4, A+8 of 8 bytes: the third crosses the second only", {{A, 8, 0x1111111111111111ULL}, {A + 4, 8, 0x2222222222222222ULL}, {A + 8, 8, 0x3333333333333333ULL}}, 3},
        {"a skipped report in the middle still seals for the next crossing",
         {{A, 8, 0x1111111111111111ULL}, {A + 16, 8, 0x5555555555555555ULL, true}, {A + 4, 8, 0x2222222222222222ULL}}, 2},
        {"the short one inside the long one: A+2 of 2 bytes in A of 8", {{A, 8, 0x1111111111111111ULL}, {A + 2, 2, 0x2222ULL}}, 2},
    };
    std::map<uint64_t, uint8_t> initial;
    for (uint64_t a = A - 8; a < A + 40; ++a) initial[a] = 0xEE; // the sentinel, around and between the regions
    for (const auto& c : cases) {
        INFO(c.name);
        const auto run = RunProduction(c.writes, initial);
        CHECK(run.packets == c.packets);
        CHECK(run.regions_disjoint);
        CHECK(run.memory == ApplyOneByOne(c.writes, initial)); // the bytes of the writes applied one by one in order
    }
}

// The decision is looked at again after a drain: the commit of that drain can have sealed the tail already.
TEST_CASE("Sample a crossing report whose drain sealed the tail does not seal again", "[query-segments]") {
    Fixture f;
    f.ledger.Reset();
    for (size_t i = 0; i < MaxPackets; ++i) {
        f.Slice(i, 1, 0, 1);
        f.ledger.Seal(i);
    }
    REQUIRE(f.ledger.InFlight() == MaxPackets);
    f.ledger.AddReport(1, 0x1000, 8); // by hand: production never registers a report with the ring full
    size_t sealed_by_helper = 0, sealed_by_commit = 0;
    bool refused = false;
    try {
        PrepareReport(f.ledger, 0x1004, 8, [&] { f.ledger.Pause(); }, [&] { f.ledger.Seal(); ++sealed_by_helper; }, [&] {
            // The fence commit of the drain: a slot is free, so the production Presync seals the tail with R1.
            f.Done(*f.ledger.Packets().front());
            Presync(f.ledger, [&] { f.ledger.Pause(); }, [&] { f.ledger.Seal(); ++sealed_by_commit; });
            f.Drain();
        });
    } catch (const std::logic_error&) {
        refused = true;
    }
    REQUIRE_FALSE(refused);
    CHECK(sealed_by_commit == 1);
    CHECK(sealed_by_helper == 0); // the tail was already sealed: nothing left to cross
    CHECK(f.ledger.TailReports() == 0);
}

// ---- 7.5-B9 and 7.5-D13: the commands QueryCacheRuntime::SyncValues records for the copies of query values.

namespace {
// A command buffer that only writes down what it is told, with the signatures vk::CommandBuffer has for these two.
struct FakeCommands {
    struct Event {
        bool barrier;
        VkPipelineStageFlags src_stage{}, dst_stage{};
        VkAccessFlags src_access{}, dst_access{};
        VkBuffer src{}, dst{};
        std::vector<VkBufferCopy> regions;
    };
    std::vector<Event> events;
    void PipelineBarrier(VkPipelineStageFlags src_stage, VkPipelineStageFlags dst_stage, VkDependencyFlags,
                         const VkMemoryBarrier& barrier) {
        events.push_back({true, src_stage, dst_stage, barrier.srcAccessMask, barrier.dstAccessMask, nullptr, nullptr, {}});
    }
    void CopyBuffer(VkBuffer src, VkBuffer dst, const std::vector<VkBufferCopy>& regions) {
        events.push_back({false, 0, 0, 0, 0, src, dst, regions});
    }
};
} // namespace

TEST_CASE("Query value copies record a transfer write to transfer write barrier before every copy", "[query-segments][query-segments-copy]") {
    // One destination, and a call that groups several destination buffers.
    for (const size_t destinations : {1U, 3U}) {
        FakeCommands recorder;
        const auto src = reinterpret_cast<VkBuffer>(uintptr_t{0x10});
        std::vector<std::pair<VkBuffer, size_t>> dst;
        std::vector<std::vector<VkBufferCopy>> copies;
        for (size_t i = 0; i < destinations; ++i) {
            dst.push_back({reinterpret_cast<VkBuffer>(uintptr_t{0x100 + i}), i * 16});
            copies.push_back({VkBufferCopy{i * 8, i * 16, 8}, VkBufferCopy{i * 8 + 8, i * 16 + 8, 4}});
        }
        Vulkan::RecordQueryValueCopies(recorder, src, dst, copies);
        REQUIRE(recorder.events.size() == 2 * destinations);
        for (size_t i = 0; i < destinations; ++i) {
            const auto& barrier = recorder.events[2 * i];
            const auto& copy = recorder.events[2 * i + 1];
            // The barrier comes first, and it is the dependency the writes need: transfer write to transfer write.
            REQUIRE(barrier.barrier);
            CHECK(barrier.src_stage == VK_PIPELINE_STAGE_TRANSFER_BIT);
            CHECK(barrier.dst_stage == VK_PIPELINE_STAGE_TRANSFER_BIT);
            CHECK(barrier.src_access == VK_ACCESS_TRANSFER_WRITE_BIT);
            CHECK(barrier.dst_access == VK_ACCESS_TRANSFER_WRITE_BIT);
            // And the copy is the real one: its source, its destination and every region.
            REQUIRE_FALSE(copy.barrier);
            CHECK(copy.src == src);
            CHECK(copy.dst == dst[i].first);
            REQUIRE(copy.regions.size() == copies[i].size());
            for (size_t r = 0; r < copy.regions.size(); ++r) {
                CHECK(copy.regions[r].srcOffset == copies[i][r].srcOffset);
                CHECK(copy.regions[r].dstOffset == copies[i][r].dstOffset);
                CHECK(copy.regions[r].size == copies[i][r].size);
            }
        }
    }
}

TEST_CASE("Query value copies record nothing for an empty group", "[query-segments][query-segments-copy]") {
    FakeCommands recorder;
    const std::vector<std::pair<VkBuffer, size_t>> dst;
    const std::vector<std::vector<VkBufferCopy>> copies;
    Vulkan::RecordQueryValueCopies(recorder, nullptr, dst, copies);
    CHECK(recorder.events.empty());
}

// ---- 7.5-B10: the host write of a report is as wide as the report the guest sees.

namespace {
// The guest memory after the synchronization writes the reports of a packet by one of the two routes: the value is
// copied from the snapshot of the GPU (entries of 8 bytes, little endian) or staged on the CPU; either way the copy
// is `width` bytes from the low end, as VkBufferCopy{size = width} does.
std::map<uint64_t, uint8_t> SynchronizeReports(Packet& packet, const std::map<uint64_t, uint8_t>& initial, bool gpu_route) {
    auto memory = initial;
    std::map<size_t, std::array<uint8_t, 8>> snapshot; // slices -> the entry the reducer wrote
    for (const auto& r : packet.reports) {
        std::array<uint8_t, 8> entry{};
        for (size_t i = 0; i < 8; ++i) entry[i] = static_cast<uint8_t>(r.absolute >> (8 * i));
        snapshot[r.slices] = entry;
    }
    for (const auto& sel : ReportsToSync(packet, [](const Report&) { return false; })) {
        if (!sel.write) continue;
        const Report& r = *sel.report;
        for (size_t i = 0; i < r.width; ++i) {
            const uint8_t byte = gpu_route ? snapshot.at(r.ReportOffset() / 8)[i] : static_cast<uint8_t>(r.absolute >> (8 * i));
            memory[r.address + i] = byte;
        }
    }
    return memory;
}
} // namespace

TEST_CASE("Sample the host write of a report is 4 bytes without a timestamp and 8 with one", "[query-segments]") {
    CHECK(ReportWidth(false) == 4);
    CHECK(ReportWidth(true) == 8);
    constexpr uint64_t A = 0x2000;
    constexpr uint64_t value = 0x1122334455667788ULL;
    std::map<uint64_t, uint8_t> initial;
    for (uint64_t a = A - 4; a < A + 24; ++a) initial[a] = 0xEE; // the sentinel of the variable next to the report
    for (const bool gpu_route : {true, false}) {
        for (const bool timestamp : {false, true}) {
            INFO((gpu_route ? "gpu route, " : "cpu route, ") << (timestamp ? "long report" : "short report"));
            Fixture f;
            f.ledger.Reset();
            f.Slice(0, 1, 0, value);
            REQUIRE(TryRegister(f.ledger, 1, [&] { f.ledger.Seal(); }, [] {}, A, ReportWidth(timestamp)));
            auto packet = f.ledger.Seal();
            f.Complete(*packet);
            const auto memory = SynchronizeReports(*packet, initial, gpu_route);
            for (uint64_t i = 0; i < 8; ++i) {
                const bool written = timestamp || i < 4;
                CHECK(memory.at(A + i) == (written ? static_cast<uint8_t>(value >> (8 * i)) : 0xEE));
            }
            CHECK(memory.at(A - 1) == 0xEE);
            CHECK(memory.at(A + 8) == 0xEE);
        }
    }
}

TEST_CASE("Sample two short reports next to each other share a packet and keep what is past them", "[query-segments]") {
    constexpr uint64_t A = 0x2000;
    std::map<uint64_t, uint8_t> initial;
    for (uint64_t a = A - 4; a < A + 24; ++a) initial[a] = 0xEE;
    for (const bool gpu_route : {true, false}) {
        Fixture f;
        f.ledger.Reset();
        f.Slice(0, 1, 0, 0xAABBCCDD11223344ULL);
        size_t sealed = 0;
        const auto checkpoint = [&] { f.ledger.Seal(); ++sealed; };
        REQUIRE(TryRegister(f.ledger, 1, checkpoint, [] {}, A, ReportWidth(false)));
        f.Slice(0, 1, 1, 1);
        REQUIRE(TryRegister(f.ledger, 2, checkpoint, [] {}, A + 4, ReportWidth(false)));
        CHECK(sealed == 0); // A and A + 4 of 4 bytes do not cross
        auto packet = f.ledger.Seal();
        f.Complete(*packet);
        const auto memory = SynchronizeReports(*packet, initial, gpu_route);
        CHECK(memory.at(A) == 0x44);
        CHECK(memory.at(A + 3) == 0x11);
        CHECK(memory.at(A + 4) == 0x45); // the second report: 0xAABBCCDD11223344 + 1, low 4 bytes
        CHECK(memory.at(A + 7) == 0x11);
        CHECK(memory.at(A + 8) == 0xEE);
    }
}

// query_copy_wait (docs/env-switches.md): which copies of a packet wait, and that the copies cover every sample once.
namespace {
// Every input entry of the packet written exactly once, from the right query, by the plan's copies.
void CheckCoverage(const std::vector<Span>& spans, const CopyPlan& plan) {
    std::map<size_t, Key> written;
    const auto apply = [&](const SampleCopy& copy) {
        REQUIRE(copy.span < spans.size());
        const Span& span = spans[copy.span];
        REQUIRE(copy.first >= span.first);
        REQUIRE(copy.first + copy.count <= span.first + span.count);
        CHECK(copy.offset - span.offset == copy.first - span.first); // the entry of the slot, in the packed input
        for (size_t i = 0; i < copy.count; ++i) {
            CHECK(written.emplace(copy.offset + i, Key{span.bank, span.generation, copy.first + i}).second);
        }
    };
    if (plan.waited) apply(*plan.waited);
    for (const auto& copy : plan.rest) apply(copy);
    size_t samples = 0;
    for (const auto& span : spans) {
        for (size_t i = 0; i < span.count; ++i) {
            REQUIRE(written.contains(span.offset + i));
            CHECK(written.at(span.offset + i) == Key{span.bank, span.generation, span.first + i});
        }
        samples += span.count;
    }
    CHECK(written.size() == samples);
}
} // namespace

TEST_CASE("Sample copies wait on every query or on the packet's newest one only (query_copy_wait)", "[query-segments]") {
    // The policy's modes in the order of core/policy_registry.h QueryCopyWait: auto, wait, last.
    CHECK(ResolveCopyWait(0, true) == CopyWait::Last);
    CHECK(ResolveCopyWait(0, false) == CopyWait::Every);
    CHECK(ResolveCopyWait(1, true) == CopyWait::Every);
    CHECK(ResolveCopyWait(1, false) == CopyWait::Every);
    CHECK(ResolveCopyWait(2, true) == CopyWait::Last);
    CHECK(ResolveCopyWait(2, false) == CopyWait::Last);
    CHECK_THROWS_AS(ResolveCopyWait(3, true), std::logic_error);

    Fixture f;
    f.ledger.Reset();
    f.Slice(1, 8, 254, 1);
    f.Slice(1, 8, 255, 2); // the end of a bank: the next slot starts a span in another
    f.ledger.AddReport(0);
    REQUIRE(TryResetTail(f.ledger, [&] { f.ledger.Seal(); }, [] {}) == ResetOutcome::Zeroed);
    f.Slice(0, 9, 0, 4);
    f.Slice(0, 9, 1, 8);
    f.Slice(0, 9, 2, 16); // the packet's newest query
    auto p = f.ledger.Seal(1);
    REQUIRE(p->spans.size() == 2);

    const auto every = PlanCopies(p->spans, CopyWait::Every);
    CHECK(!every.waited);
    REQUIRE(every.rest.size() == 2);
    for (const auto& copy : every.rest) CHECK(copy.wait);
    CheckCoverage(p->spans, every);

    const auto last = PlanCopies(p->spans, CopyWait::Last);
    REQUIRE(last.waited);
    CHECK(last.waited->wait);
    CHECK(last.waited->span == 1);
    CHECK(last.waited->first == 2);
    CHECK(last.waited->count == 1);
    CHECK(last.waited->offset == 4); // two samples of bank 1, then slots 0 and 1 of bank 0
    for (const auto& copy : last.rest) CHECK(!copy.wait);
    CheckCoverage(p->spans, last);

    // A packet of one query: the waited copy is all of it, nothing is left without the wait.
    Fixture g;
    g.ledger.Reset();
    g.Slice(2, 1, 7, 5);
    auto single = g.ledger.Seal(0);
    const auto one = PlanCopies(single->spans, CopyWait::Last);
    REQUIRE(one.waited);
    CHECK(one.waited->first == 7);
    CHECK(one.rest.empty());
    CheckCoverage(single->spans, one);
    // A packet without slices (only reports) copies nothing in either mode.
    Fixture h;
    h.ledger.Reset();
    auto empty = h.ledger.Seal(0);
    CHECK(!PlanCopies(empty->spans, CopyWait::Last).waited);
    CHECK(PlanCopies(empty->spans, CopyWait::Last).rest.empty());
    CHECK(PlanCopies(empty->spans, CopyWait::Every).rest.empty());
}

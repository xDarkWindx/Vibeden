// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/speed-round.md V10.3: video_core/draw_path_stats.h, the accumulators and the log lines of the measure before the
// design of a persistent draw (draw coherence, fast uniform copies, compact table split, flush batches, macro write
// runs, ring by engine and method costs). Run by tools/frame-stats-harness (-O2, ThreadSanitizer, ASan+UBSan) and its
// draw-path-mutants.py.

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/draw_path_stats.h"

namespace {
namespace D = VideoCommon::DrawPathStats;

bool Contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

D::Snapshot Snap(const void* pipeline, std::uint64_t base, std::uint64_t epoch = 7) {
    D::Snapshot snapshot;
    snapshot.pipeline = pipeline;
    for (std::size_t field = 0; field < D::FieldCount; ++field) {
        snapshot.fields[field] = base + field;
    }
    snapshot.epochs.fill(epoch);
    return snapshot;
}

struct Key {
    const void* channel{};
    std::size_t address_space{};
    std::uint64_t generation{};
    std::uint64_t epoch{};
    std::uint64_t gpu_addr{};
    std::uint32_t size{};
};
} // namespace

TEST_CASE("Coherence: a pipeline's first use is not compared, the next one is", "[draw-path-stats]") {
    D::Coherence coherence;
    int pipeline_a = 0;
    D::Snapshot kept_a;
    coherence.Note(kept_a, Snap(&pipeline_a, 100));
    CHECK(kept_a.pipeline == &pipeline_a);
    coherence.Note(kept_a, Snap(&pipeline_a, 100));
    const auto c = coherence.Take();
    CHECK(c.draws == 2);
    CHECK(c.first_use == 1);
    CHECK(c.same_pipeline == 1);
    for (std::size_t field = 0; field < D::FieldCount; ++field) {
        CHECK(c.same[field] == 1);
    }
    CHECK(c.all_same == 1);
    CHECK(c.all_same_consecutive == 1);
    CHECK(c.all_same_no_epoch == 1);
    CHECK(c.epoch_changed == std::array<std::uint64_t, D::EpochCount>{});
}

TEST_CASE("Coherence: each field and epoch is counted on its own", "[draw-path-stats]") {
    for (std::size_t changed = 0; changed < D::FieldCount; ++changed) {
        D::Coherence coherence;
        int pipeline = 0;
        D::Snapshot kept;
        coherence.Note(kept, Snap(&pipeline, 10));
        D::Snapshot now = Snap(&pipeline, 10);
        now.fields[changed] ^= 0xff;
        coherence.Note(kept, now);
        const auto c = coherence.Take();
        for (std::size_t field = 0; field < D::FieldCount; ++field) {
            CHECK(c.same[field] == (field == changed ? 0u : 1u));
        }
        CHECK(c.all_same == 0);
        CHECK(c.all_same_consecutive == 0);
        CHECK(c.all_same_no_epoch == 0);
        CHECK(kept.fields[changed] == now.fields[changed]); // the use is kept
    }
    for (std::size_t moved = 0; moved < D::EpochCount; ++moved) {
        D::Coherence coherence;
        int pipeline = 0;
        D::Snapshot kept;
        coherence.Note(kept, Snap(&pipeline, 10));
        D::Snapshot now = Snap(&pipeline, 10);
        ++now.epochs[moved];
        coherence.Note(kept, now);
        const auto c = coherence.Take();
        for (std::size_t epoch = 0; epoch < D::EpochCount; ++epoch) {
            CHECK(c.epoch_changed[epoch] == (epoch == moved ? 1u : 0u));
        }
        CHECK(c.all_same == 1);
        CHECK(c.all_same_no_epoch == 0);
    }
}

TEST_CASE("Coherence: compares with the same pipeline's last use, not with the draw before", "[draw-path-stats]") {
    D::Coherence coherence;
    int a = 0, b = 0;
    D::Snapshot kept_a, kept_b;
    coherence.Note(kept_a, Snap(&a, 100));
    coherence.Note(kept_b, Snap(&b, 500));
    coherence.Note(kept_a, Snap(&a, 100)); // equal to a's last use, not to b's draw just before
    auto c = coherence.Take();
    CHECK(c.draws == 3);
    CHECK(c.first_use == 2);
    CHECK(c.same_pipeline == 0);
    CHECK(c.all_same == 1);
    CHECK(c.all_same_consecutive == 0);
    // Take keeps the last pipeline: the next draw of a is consecutive.
    coherence.Note(kept_a, Snap(&a, 100));
    c = coherence.Take();
    CHECK(c.same_pipeline == 1);
    CHECK(c.all_same_consecutive == 1);
    // Reset forgets it.
    coherence.Reset();
    coherence.Note(kept_a, Snap(&a, 100));
    CHECK(coherence.Take().same_pipeline == 0);
}

TEST_CASE("Coherence: the line", "[draw-path-stats]") {
    D::CoherenceCounters c;
    c.draws = 400;
    c.first_use = 200;
    c.same_pipeline = 100;
    c.same = {200, 150, 100, 50, 20, 10, 2};
    c.all_same = 40;
    c.all_same_consecutive = 30;
    c.epoch_changed = {4, 8, 16};
    c.all_same_no_epoch = 20;
    const std::string line = D::FormatCoherence(c, 4.0);
    CHECK(line ==
          "Draw coherence with the last use of the same pipeline (V10.3 item 1): draws 100/s, of which a pipeline's "
          "first use 50/s; the pipeline of the draw just before 25.0% of the draws. Of the compared draws, equal: "
          "handle words 100.0%, view and sampler ids 75.0%, uniform bindings 50.0%, storage bindings 25.0%, vertex "
          "bindings 10.0%, index binding 5.0%, fast uniform bytes 1.0%; every field 20.0% (and the pipeline of the "
          "draw just before 15.0%). Moved since that use: mapping generation 2.0%, buffer cache epoch 4.0%, texture "
          "bank generation 8.0%; every field equal and no epoch moved 10.0%");
    CHECK(Contains(D::FormatCoherence(D::CoherenceCounters{}, 0.0), "draws 0/s"));
}

namespace {
using Inputs = std::array<std::uint64_t, D::SimInputs>;
Inputs In(std::uint64_t handles, std::uint64_t banks = 2, std::uint64_t uniform = 3, std::uint64_t storage = 4,
          std::uint64_t bytes = 5) {
    return {handles, banks, uniform, storage, bytes};
}
constexpr std::size_t kHandles = static_cast<std::size_t>(D::SimField::Handles);
constexpr std::size_t kBanks = static_cast<std::size_t>(D::SimField::Banks);
constexpr std::size_t kAll = static_cast<std::size_t>(D::SimField::All);
std::uint64_t Pos(const D::SimulationCounters& c, std::size_t field, D::Position position) {
    return c.position[field][static_cast<std::size_t>(position)];
}
std::uint64_t AgeCount(const D::SimulationCounters& c, std::size_t field, D::Age age) {
    return c.age[field][static_cast<std::size_t>(age)];
}
} // namespace

TEST_CASE("Simulation: position of the hash among the last distinct ones", "[draw-path-stats]") {
    D::Simulation simulation;
    D::SimulationState kept;
    // Handles 1..9 once each (the first draw is the pipeline's first use, the rest are all new), then hash 1 again: it
    // was evicted by the ninth distinct hash, so outside; then 9 is at position 2 (1 just took the front).
    for (std::uint64_t h = 1; h <= 9; ++h) {
        simulation.Note(kept, In(h), 10, false);
    }
    simulation.Note(kept, In(1), 10, false);
    simulation.Note(kept, In(9), 10, false);
    D::SimulationCounters c = simulation.Take();
    CHECK(c.draws == 11);
    CHECK(c.first_use == 1);
    CHECK(Pos(c, kHandles, D::Position::Outside) == 9); // 8 new hashes after the first, then the evicted 1
    CHECK(Pos(c, kHandles, D::Position::UpToTwo) == 1);
    CHECK(Pos(c, kHandles, D::Position::First) == 0);
    // The other fields never changed: always position 1.
    CHECK(Pos(c, kBanks, D::Position::First) == 10);
    CHECK(Pos(c, kBanks, D::Position::Outside) == 0);
}

TEST_CASE("Simulation: the four position buckets and the move to the front", "[draw-path-stats]") {
    D::Simulation simulation;
    D::SimulationState kept;
    for (std::uint64_t h = 1; h <= 8; ++h) {
        simulation.Note(kept, In(h), 1, false); // list, most recent first: 8 7 6 5 4 3 2 1
    }
    (void)simulation.Take();
    simulation.Note(kept, In(8), 1, false); // position 1; list unchanged
    simulation.Note(kept, In(7), 1, false); // position 2; list 7 8 6 5 4 3 2 1
    simulation.Note(kept, In(6), 1, false); // position 3 (up to 4); list 6 7 8 5 4 3 2 1
    simulation.Note(kept, In(4), 1, false); // position 5 (up to 8); list 4 6 7 8 5 3 2 1
    simulation.Note(kept, In(1), 1, false); // position 8 (up to 8); list 1 4 6 7 8 5 3 2
    simulation.Note(kept, In(7), 1, false); // position 4 (up to 4), the edge of the bucket
    const D::SimulationCounters c = simulation.Take();
    CHECK(Pos(c, kHandles, D::Position::First) == 1);
    CHECK(Pos(c, kHandles, D::Position::UpToTwo) == 1);
    CHECK(Pos(c, kHandles, D::Position::UpToFour) == 2);
    CHECK(Pos(c, kHandles, D::Position::UpToEight) == 2);
    CHECK(Pos(c, kHandles, D::Position::Outside) == 0);
}

TEST_CASE("Simulation: fields are independent and the five together need all of them", "[draw-path-stats]") {
    D::Simulation simulation;
    D::SimulationState kept;
    simulation.Note(kept, In(1, 10), 1, false);
    simulation.Note(kept, In(2, 20), 1, false);
    (void)simulation.Take();
    // Handles and banks each go back to their older value, but not both from the same draw: the pair is new.
    simulation.Note(kept, In(1, 20), 1, false);
    const D::SimulationCounters c = simulation.Take();
    CHECK(Pos(c, kHandles, D::Position::UpToTwo) == 1);
    CHECK(Pos(c, kBanks, D::Position::First) == 1);
    CHECK(Pos(c, kAll, D::Position::Outside) == 1);
    // And the same pair again is a hit of the five together.
    simulation.Note(kept, In(1, 20), 1, false);
    CHECK(Pos(simulation.Take(), kAll, D::Position::First) == 1);
}

TEST_CASE("Simulation: pipelines keep separate lists and a first use is not compared", "[draw-path-stats]") {
    D::Simulation simulation;
    D::SimulationState a, b;
    simulation.Note(a, In(1), 1, false);
    simulation.Note(b, In(1), 1, false); // hash 1 is in a's list, not in b's: b's first use
    simulation.Note(a, In(1), 1, false);
    const D::SimulationCounters c = simulation.Take();
    CHECK(c.draws == 3);
    CHECK(c.first_use == 2);
    CHECK(Pos(c, kHandles, D::Position::First) == 1);
    CHECK(Pos(c, kHandles, D::Position::Outside) == 0);
}

TEST_CASE("Simulation: the age of a hit", "[draw-path-stats]") {
    D::Simulation simulation;
    D::SimulationState kept;
    simulation.Note(kept, In(1), 5, false);
    simulation.Note(kept, In(2), 5, false);
    (void)simulation.Take();
    simulation.Note(kept, In(2), 5, false); // used in this frame
    simulation.Note(kept, In(1), 6, false); // last used in the frame before
    simulation.Note(kept, In(2), 9, false); // last used at 5: older
    simulation.Note(kept, In(2), 3, false); // the frame counter went backwards: older, not a wrap to "same"
    const D::SimulationCounters c = simulation.Take();
    CHECK(AgeCount(c, kHandles, D::Age::SameFrame) == 1);
    CHECK(AgeCount(c, kHandles, D::Age::PreviousFrame) == 1);
    CHECK(AgeCount(c, kHandles, D::Age::Older) == 2);
}

TEST_CASE("Simulation: Take empties the counters and keeps the lists; Reset empties the counters", "[draw-path-stats]") {
    D::Simulation simulation;
    D::SimulationState kept;
    simulation.Note(kept, In(1), 1, false);
    CHECK(simulation.Take().draws == 1);
    simulation.Note(kept, In(1), 1, false);
    D::SimulationCounters c = simulation.Take();
    CHECK(c.draws == 1);
    CHECK(c.first_use == 0);
    CHECK(Pos(c, kHandles, D::Position::First) == 1);
    simulation.Note(kept, In(1), 1, false);
    simulation.Reset();
    CHECK(simulation.Take().draws == 0);
}

TEST_CASE("Simulation: the compact table cut counts only the draws with a table, from the one history", "[draw-path-stats]") {
    D::Simulation simulation;
    D::SimulationState kept;
    simulation.Note(kept, In(1, 10), 5, false); // pipeline's first use, no table
    simulation.Note(kept, In(2, 20), 5, true);  // first use is over: new hashes, table; outside for both fields
    simulation.Note(kept, In(1, 10), 5, false); // no table: feeds the history, not the cut; list 1 2
    simulation.Note(kept, In(2, 10), 6, true);  // handles 2 at position 2 (used in 5); banks 10 at position 1 (used in 5)
    simulation.Note(kept, In(2, 30), 6, true);  // handles 2 at position 1 (same frame); banks 30 is new
    simulation.Note(kept, In(1, 20), 9, true);  // handles 1 at position 2 (older); banks 20 at position 3 (older)
    const D::SimulationCounters c = simulation.Take();
    CHECK(c.draws == 6);
    CHECK(c.table_draws == 4);
    CHECK(c.table_first_use == 0);
    const auto table_pos = [&](std::size_t field, D::Position position) {
        return c.table_position[field][static_cast<std::size_t>(position)];
    };
    const auto table_age = [&](std::size_t field, D::Age age) {
        return c.table_age[field][static_cast<std::size_t>(age)];
    };
    CHECK(table_pos(kHandles, D::Position::Outside) == 1);
    CHECK(table_pos(kHandles, D::Position::UpToTwo) == 2);
    CHECK(table_pos(kHandles, D::Position::First) == 1);
    CHECK(table_pos(kHandles, D::Position::UpToFour) == 0);
    CHECK(table_pos(kBanks, D::Position::Outside) == 2);
    CHECK(table_pos(kBanks, D::Position::First) == 1);
    CHECK(table_pos(kBanks, D::Position::UpToFour) == 1);
    // The draw without a table is in the all-draws counts (one history) and out of the cut.
    CHECK(Pos(c, kHandles, D::Position::UpToTwo) == 3);
    CHECK(table_age(kHandles, D::Age::SameFrame) == 1);
    CHECK(table_age(kHandles, D::Age::PreviousFrame) == 1);
    CHECK(table_age(kHandles, D::Age::Older) == 1);
    CHECK(table_age(kBanks, D::Age::PreviousFrame) == 1);
    CHECK(table_age(kBanks, D::Age::Older) == 1);
    CHECK(table_age(kBanks, D::Age::SameFrame) == 0);
    // A first use with a table counts as such, and is not compared.
    D::SimulationState other;
    simulation.Note(other, In(7), 1, true);
    const D::SimulationCounters d = simulation.Take();
    CHECK(d.table_draws == 1);
    CHECK(d.table_first_use == 1);
    CHECK(d.table_position[kHandles][static_cast<std::size_t>(D::Position::Outside)] == 0);
}

TEST_CASE("Simulation: the line", "[draw-path-stats]") {
    D::SimulationCounters c;
    c.draws = 400;
    c.first_use = 200; // compared: 200
    c.position[0] = {100, 20, 20, 20, 40};
    c.position[1] = {200, 0, 0, 0, 0};
    c.position[5] = {10, 10, 10, 10, 160};
    c.age[0] = {80, 40, 40};
    c.age[5] = {0, 0, 0};
    c.table_draws = 200;
    c.table_first_use = 100; // compared: 100
    c.table_position[0] = {10, 20, 30, 20, 20};
    c.table_position[1] = {50, 0, 0, 0, 50};
    c.table_age[0] = {10, 20, 70};
    c.table_age[1] = {0, 0, 0};
    const std::string line = D::FormatSimulation(c, 4.0);
    CHECK(Contains(line, "Draw storage simulation (DP0): draws 100/s, of which a pipeline's first use 50/s. Of the "
                         "compared draws, the hit rate of keeping 1/2/4/8 results per pipeline: handle words "
                         "50.0%/60.0%/70.0%/80.0%, view and sampler ids 100.0%/100.0%/100.0%/100.0%, "));
    CHECK(Contains(line, "the five together 5.0%/10.0%/15.0%/20.0%. Age of the hits within 8, last use in the same "
                         "frame/previous frame/older: handle words 50.0%/25.0%/25.0%, "));
    CHECK(Contains(line, "the five together 0.0%/0.0%/0.0%"));
    CHECK(Contains(line, "0.0%/0.0%/0.0%. Draws with a compact table: 50/s, of which a pipeline's first use 25/s. Of "
                         "those compared, the hit rate of keeping 1/2/4/8 results per pipeline: handle words "
                         "10.0%/30.0%/60.0%/80.0%, view and sampler ids 50.0%/50.0%/50.0%/50.0%; age of the hits "
                         "within 8, same frame/previous frame/older: handle words 10.0%/20.0%/70.0%, view and "
                         "sampler ids 0.0%/0.0%/0.0%"));
    CHECK(Contains(D::FormatSimulation(D::SimulationCounters{}, 0.0), "draws 0/s"));
}

TEST_CASE("Uniform memo misses: the first difference", "[draw-path-stats]") {
    int channel_a = 0, channel_b = 0;
    const Key kept{&channel_a, 1, 10, 20, 0x1000, 256};
    CHECK(D::ClassifyUniformMiss<Key>(nullptr, kept) == D::UniformMiss::NoEntry);
    CHECK(D::ClassifyUniformMiss(&kept, kept) == D::UniformMiss::BindingChanged);
    Key now = kept;
    now.channel = &channel_b;
    CHECK(D::ClassifyUniformMiss(&kept, now) == D::UniformMiss::Channel);
    now = kept;
    now.address_space = 2;
    CHECK(D::ClassifyUniformMiss(&kept, now) == D::UniformMiss::Channel);
    now = kept;
    now.generation = 11;
    now.gpu_addr = 0x2000; // the generation comes first
    CHECK(D::ClassifyUniformMiss(&kept, now) == D::UniformMiss::Generation);
    now = kept;
    now.epoch = 21;
    now.size = 1;
    CHECK(D::ClassifyUniformMiss(&kept, now) == D::UniformMiss::Epoch);
    now = kept;
    now.gpu_addr = 0x2000;
    now.size = 1;
    CHECK(D::ClassifyUniformMiss(&kept, now) == D::UniformMiss::Address);
    now = kept;
    now.size = 512;
    CHECK(D::ClassifyUniformMiss(&kept, now) == D::UniformMiss::Size);
}

TEST_CASE("Uniform copies and misses: counters and the line", "[draw-path-stats]") {
    D::UniformMissCounters counters;
    D::NoteUniformMiss(counters, D::UniformMiss::NoEntry);
    D::NoteUniformMiss(counters, D::UniformMiss::Generation);
    D::NoteUniformMiss(counters, D::UniformMiss::Generation);
    D::NoteUniformMiss(counters, D::UniformMiss::BindingChanged);
    D::UniformTotals totals;
    totals.draws = 4;
    totals.fast_calls = 10;
    totals.fast_bytes = 4096;
    totals.root_calls = 2;
    totals.root_bytes = 512;
    D::TakeMisses(counters, totals);
    CHECK(totals.misses[static_cast<std::size_t>(D::UniformMiss::Generation)] == 2);
    CHECK(counters.misses[static_cast<std::size_t>(D::UniformMiss::Generation)].load() == 0);
    CHECK(D::FormatUniform(totals) ==
          "Fast uniform copies (V10.3 item 2), per draw: from guest memory 2.50 copies of 1024 B; native root tables "
          "0.50 copies of 128 B. Uniform bind memo misses per draw by the first difference: nothing kept 0.250, channel "
          "or address space 0.000, mapping generation 0.500, buffer cache epoch 0.000, GPU address 0.000, size 0.000, "
          "binding changed since 0.250");
}

TEST_CASE("Compact table split: spans by kind of draw", "[draw-path-stats]") {
    D::TableSplit split;
    split.Note(true, {10, 20, 30}, {14, 26, 38});
    split.Note(false, {14, 26, 38}, {15, 27, 39});
    split.Note(false, {100, 0, 0}, {50, 10, 10}); // went back: a report in between
    CHECK(split.draws == std::array<std::uint64_t, 2>{1, 1});
    CHECK(split.ticks[1] == std::array<std::uint64_t, 3>{4, 6, 8});
    CHECK(split.ticks[0] == std::array<std::uint64_t, 3>{1, 1, 1});
    CHECK(split.unmeasured == 1);
    CHECK(D::FormatTableSplit(split, 2.0, 1.0) ==
          "Texture spans by compact table (V10.3 item 3, gate G1): draws with a compact table 1/s, us per draw handles "
          "2.00, resolve 3.00, push images 4.00; draws without 1/s, us per draw handles 0.50, resolve 0.50, push images "
          "0.50; share of the three spans in draws with a table 85.7%; draws not measured 1");
}

TEST_CASE("Flush batches: origins and effects", "[draw-path-stats]") {
    CHECK(D::CbufOrigin(4) == D::OriginCbufOneWord);
    CHECK(D::CbufOrigin(8) == D::OriginCbufWords);
    CHECK(D::ClassifyBatch(0) == D::BatchOrigin::Unknown);
    CHECK(D::ClassifyBatch(D::OriginCbufOneWord) == D::BatchOrigin::CbufOneWord);
    CHECK(D::ClassifyBatch(D::OriginCbufWords) == D::BatchOrigin::CbufWords);
    CHECK(D::ClassifyBatch(D::OriginCbufOneWord | D::OriginCbufWords) == D::BatchOrigin::CbufBoth);
    CHECK(D::ClassifyBatch(D::OriginInline) == D::BatchOrigin::Inline);
    CHECK(D::ClassifyBatch(D::OriginInline | D::OriginCbufWords) == D::BatchOrigin::Mixed);
    CHECK(D::ClassifyBatch(D::OriginInline | D::OriginCbufOneWord) == D::BatchOrigin::Mixed);

    D::FlushCounters counters;
    D::NoteAddition(counters, D::OriginCbufOneWord);
    D::NoteAddition(counters, D::OriginCbufWords);
    D::NoteAddition(counters, D::OriginCbufWords);
    D::NoteAddition(counters, D::OriginInline);
    D::NoteBatch(counters, D::OriginCbufOneWord, true, false);
    D::NoteBatch(counters, D::OriginCbufWords, false, true);
    D::NoteBatch(counters, D::OriginCbufWords | D::OriginInline, true, true);
    D::NoteBatch(counters, 0, false, false);
    const auto t = D::TakeFlush(counters);
    CHECK(t.cbuf_one_word == 1);
    CHECK(t.cbuf_words == 2);
    CHECK(t.inline_writes == 1);
    CHECK(t.batches == 4);
    CHECK(t.texture_changed == 2);
    CHECK(t.buffer_touched == 2);
    CHECK(t.neither == 1);
    CHECK(counters.batches.load() == 0);
    CHECK(D::FormatFlush(t, 1.0) ==
          "Flush caching batches by origin (V10.3 item 4): 4/s; only constant buffer uploads of one word 1/s, only of "
          "several words 1/s, of both 0/s, only deferred inline uploads 0/s, constant buffer and inline 1/s, no origin "
          "noted 1/s; additions: constant buffer uploads of one word 1/s, of several words 2/s, deferred inline uploads "
          "1/s; batches that marked an image 2/s, with a range on a registered buffer 2/s, neither 1/s (the shader "
          "cache is not asked)");
}

TEST_CASE("Macro runs: run lengths and what ends a run", "[draw-path-stats]") {
    CHECK(D::RunBucket(1) == 0);
    CHECK(D::RunBucket(2) == 1);
    CHECK(D::RunBucket(3) == 1);
    CHECK(D::RunBucket(4) == 2);
    CHECK(D::RunBucket(7) == 2);
    CHECK(D::RunBucket(8) == 3);
    CHECK(D::RunBucket(16) == 4);
    CHECK(D::RunBucket(31) == 4);
    CHECK(D::RunBucket(32) == 5);
    CHECK(D::RunBucket(1000) == 5);

    using O = D::WriteOutcome;
    D::MacroRuns runs;
    // Macro 1: 3 sent, a repeat and a C-2 skip in between (no break), an executable write, 1 more, end.
    runs.Note(O::NotExecutableSent);
    runs.Note(O::NotExecutableRepeat);
    runs.Note(O::NotExecutableSent);
    runs.Note(O::ExecutableLeftOut);
    runs.Note(O::OutsideRegisters);
    runs.Note(O::NotExecutableSent);
    runs.Note(O::ExecutableSent);
    runs.Note(O::NotExecutableSent);
    runs.EndMacro();
    // Macro 2: only executable writes; macro 3: nothing.
    runs.Note(O::ExecutableSent);
    runs.EndMacro();
    runs.EndMacro();
    runs.NoteDirectRepeat();
    const auto& t = runs.Totals();
    CHECK(t.invocations == 3);
    CHECK(t.writes == std::array<std::uint64_t, D::WriteOutcomeCount>{4, 1, 2, 1, 1});
    CHECK(t.direct_repeats == 1);
    CHECK(t.runs == 2);
    CHECK(t.run_writes == 4);
    CHECK(t.runs_by_length == std::array<std::uint64_t, D::RunBuckets>{1, 1, 0, 0, 0, 0});
    CHECK(t.writes_by_length == std::array<std::uint64_t, D::RunBuckets>{1, 3, 0, 0, 0, 0});
    CHECK(t.longest_run == 3);
}

TEST_CASE("Macro runs: publish, take and the line", "[draw-path-stats]") {
    using O = D::WriteOutcome;
    D::MacroCounters counters;
    D::MacroRuns runs;
    for (int i = 0; i < 40; ++i) {
        runs.Note(O::NotExecutableSent);
    }
    runs.EndMacro();
    D::Publish(runs, counters);
    CHECK(runs.Totals().invocations == 0); // handed over
    for (int i = 0; i < 2; ++i) {
        runs.Note(O::NotExecutableSent);
    }
    runs.Note(O::ExecutableSent);
    runs.NoteDirectRepeat();
    runs.EndMacro();
    D::Publish(runs, counters);
    const auto t = D::TakeMacro(counters);
    CHECK(t.invocations == 2);
    CHECK(t.runs == 2);
    CHECK(t.run_writes == 42);
    CHECK(t.longest_run == 40);
    CHECK(counters.longest_run.load() == 0);
    CHECK(D::FormatMacroWrites(t, 2.0) ==
          "Front macro writes, 3D engine (V10.3 item 5): macros 1/s, 21.5 writes each; not executable sent 21/s, not "
          "executable left out as repeats 0/s, executable sent 0/s, executable left out by the instance loop 0/s, past "
          "the registers 0/s; runs of not-executable writes sent 1/s, 21.00 writes each, longest 40; by length 1: 0/s "
          "(0.0% of the writes), 2-3: 0/s (4.8% of the writes), 4-7: 0/s (0.0% of the writes), 8-15: 0/s (0.0% of the "
          "writes), 16-31: 0/s (0.0% of the writes), 32+: 0/s (95.2% of the writes); command stream writes left out as "
          "repeats 0/s");
}

TEST_CASE("Macro counters: two fronts publishing at once lose nothing", "[draw-path-stats]") {
    D::MacroCounters counters;
    const auto front = [&counters](std::uint64_t length) {
        D::MacroRuns runs;
        for (int macro = 0; macro < 2000; ++macro) {
            for (std::uint64_t i = 0; i < length; ++i) {
                runs.Note(D::WriteOutcome::NotExecutableSent);
            }
            runs.EndMacro();
            D::Publish(runs, counters);
        }
    };
    std::thread first{front, 3};
    std::thread second{front, 5};
    first.join();
    second.join();
    const auto t = D::TakeMacro(counters);
    CHECK(t.invocations == 4000);
    CHECK(t.run_writes == 2000 * 8);
    CHECK(t.longest_run == 5);
}

TEST_CASE("Engine registry: classes by pointer, unknown when not bound", "[draw-path-stats]") {
    D::EngineRegistry<2> registry;
    int a = 0, b = 0, c = 0;
    CHECK(registry.Find(&a) == D::EngineClass::Unknown);
    registry.Note(&a, D::EngineClass::Maxwell3D);
    registry.Note(&b, D::EngineClass::Compute);
    registry.Note(&a, D::EngineClass::Dma); // bound again as another engine type
    CHECK(registry.Find(&a) == D::EngineClass::Dma);
    CHECK(registry.Find(&b) == D::EngineClass::Compute);
    CHECK_FALSE(registry.Full());
    registry.Note(&c, D::EngineClass::TwoD);
    CHECK(registry.Full());
    CHECK(registry.Find(&c) == D::EngineClass::Unknown);
    registry.Reset();
    CHECK_FALSE(registry.Full());
    CHECK(registry.Find(&a) == D::EngineClass::Unknown);
    registry.Note(&c, D::EngineClass::TwoD);
    CHECK(registry.Find(&c) == D::EngineClass::TwoD);
}

TEST_CASE("Engine registry fed by the bind for the MD mechanism with statistics off", "[draw-path-stats]") {
    D::EngineRegistry<4> registry;
    int engine3d = 0, other = 0;
    // macro_memory_reads=drain, statistics off: nothing is noted (and nothing new runs).
    CHECK_FALSE(D::NoteBoundEngine(registry, &other, D::EngineClass::Compute, false, false));
    CHECK(registry.Find(&other) == D::EngineClass::Unknown);
    // macro_memory_reads=snapshot, statistics off: the 3D engine is Maxwell3D (5 FPS bug: it was Unknown).
    CHECK(D::NoteBoundEngine(registry, &engine3d, D::EngineClass::Maxwell3D, false, true));
    CHECK(registry.Find(&engine3d) == D::EngineClass::Maxwell3D);
    // Statistics at full, policy at drain: as before.
    CHECK(D::NoteBoundEngine(registry, &other, D::EngineClass::Compute, true, false));
    CHECK(registry.Find(&other) == D::EngineClass::Compute);
}

TEST_CASE("Method costs: net time, triggering entries and the dearest", "[draw-path-stats]") {
    D::MethodCosts costs;
    costs.Note(0x100, 50, 0);
    costs.Note(0x100, 50, 0);
    costs.Note(0x200, 1000, 900); // 100 net, triggered
    costs.Note(0x300, 10, 30);    // triggered more than measured: 0 net
    for (int i = 0; i < 3; ++i) {
        costs.Note(0x50, 10, 0); // the most entries, less time
    }
    costs.Note(0x2000, 7, 0); // past the table
    costs.NoteUnmeasured();
    CHECK(costs.Entries() == 8);
    CHECK(costs.NetTicks() == 237);
    CHECK(costs.EntriesTriggering() == 2);
    CHECK(costs.Outside() == 1);
    CHECK(costs.Unmeasured() == 1);
    const auto top = costs.Dearest();
    CHECK(top[0].method == 0x100); // 100 ticks, ties go to the lower method
    CHECK(top[0].count == 2);
    CHECK(top[1].method == 0x200);
    CHECK(top[1].triggered == 1);
    CHECK(top[2].method == 0x50);
    CHECK(top[2].count == 3);
    CHECK(top[3].count == 0); // 0x300 has no net time
    costs.Reset();
    CHECK(costs.Entries() == 0);
    CHECK(costs.Dearest()[0].count == 0);
}

TEST_CASE("Method costs: the dearest are by time, not by entries", "[draw-path-stats]") {
    D::MethodCosts costs;
    for (std::uint32_t method = 1; method <= D::MethodCosts::TopCount; ++method) {
        costs.Note(method, 100 + method, 0);
    }
    for (int i = 0; i < 50; ++i) {
        costs.Note(0x99, 1, 0); // many entries, 50 ticks in all: below every one above
    }
    const auto top = costs.Dearest();
    CHECK(top[0].method == D::MethodCosts::TopCount);
    for (const auto& entry : top) {
        CHECK(entry.method != 0x99);
    }
}

TEST_CASE("Ring by engine: the line", "[draw-path-stats]") {
    D::RingByEngine ring;
    ring.Note(D::EngineClass::Maxwell3D, 0, 30);
    ring.Note(D::EngineClass::Maxwell3D, 1, 30);
    ring.Note(D::EngineClass::Compute, 2, 40);
    ring.Note(D::EngineClass::Unknown, 0, 0);
    CHECK(ring.entries[0] == std::array<std::uint64_t, 3>{1, 1, 0});
    CHECK(ring.ticks[0] == 60);
    D::MethodCosts costs;
    costs.Note(0x45, 2000, 0);
    costs.Note(0x45, 2000, 1000);
    const std::string line = D::FormatRing(ring, costs, 1000.0, 1000.0, 1.0);
    CHECK(line ==
          "Back thread ring by engine (V10.3 items 5 and 6), method / macro write / multi-word entries and % of wall "
          "time: 3D 1/s / 1/s / 0/s 6.0%; compute 0/s / 0/s / 1/s 4.0%; DMA 0/s / 0/s / 0/s 0.0%; 2D 0/s / 0/s / 0/s "
          "0.0%; other engines 0/s / 0/s / 0/s 0.0%; engine not known 1/s / 0/s / 0/s 0.0%. 3D single-word entries "
          "without what they trigger (draws, clears, compute, DMA, inline uploads, the method sink): 2/s, 1500 ns each, "
          "50.0% triggered work, not measured 0; most time, method: entries, ns each, % triggering: 0x45: 2/s, 1500, "
          "50.0%");
    CHECK(Contains(D::FormatRing(D::RingByEngine{}, D::MethodCosts{}, 0.0, 0.0, 1.0), "% triggering: none"));
}

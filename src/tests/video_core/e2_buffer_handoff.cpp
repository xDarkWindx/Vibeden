// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.48 item 3 (E2-3): the pure parts of video_core/e2_buffer_handoff.h, the real header. The
// buffers, the render thread's progress and the GPU's completion are models (a synthetic clock); the buffer cache
// runtime instantiates the same templates with Vulkan's buffers and the scheduler.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/e2_buffer_handoff.h"

namespace E2BH = VideoCommon::E2BufferHandoff;

TEST_CASE("e2_buffer_handoff: the modes, where they act and their names", "[e2-buffer-handoff]") {
    CHECK_FALSE(E2BH::Active(E2BH::Mode::Off, true));
    CHECK_FALSE(E2BH::Active(E2BH::Mode::Off, false));
    CHECK(E2BH::Active(E2BH::Mode::On, true));
    CHECK_FALSE(E2BH::Active(E2BH::Mode::On, false));
    CHECK(std::string{E2BH::Name(E2BH::Mode::Off)} == "off");
    CHECK(std::string{E2BH::Name(E2BH::Mode::On)} == "on");
    // The values of the policy's mode indices (core/policy_registry.h E2BufferHandoff).
    CHECK(static_cast<int>(E2BH::Mode::Off) == 0);
    CHECK(static_cast<int>(E2BH::Mode::On) == 1);
}

TEST_CASE("e2_buffer_handoff: who touches the guest descriptor queue, by half and slot", "[e2-buffer-handoff]") {
    using H = E2BH::Half;
    // Without the record (policy off, or any draw that is not posted: lent, synchronous, compute): as before, the whole
    // draw and E's half acquire and write the queue, R's half only writes its texture ranges into E's acquisition.
    CHECK(E2BH::AcquiresQueue(H::Whole, false));
    CHECK(E2BH::AcquiresQueue(H::E, false));
    CHECK_FALSE(E2BH::AcquiresQueue(H::R, false));
    CHECK_FALSE(E2BH::RecordsOnE(H::Whole, false));
    CHECK_FALSE(E2BH::RecordsOnE(H::E, false));
    CHECK_FALSE(E2BH::WritesOnR(H::R, false));
    // With it: E records and never acquires; R acquires and writes; nothing else changes meaning.
    CHECK_FALSE(E2BH::AcquiresQueue(H::E, true));
    CHECK(E2BH::AcquiresQueue(H::R, true));
    CHECK(E2BH::RecordsOnE(H::E, true));
    CHECK_FALSE(E2BH::RecordsOnE(H::R, true));
    CHECK_FALSE(E2BH::RecordsOnE(H::Whole, true));
    CHECK(E2BH::WritesOnR(H::R, true));
    CHECK_FALSE(E2BH::WritesOnR(H::E, true));
    CHECK_FALSE(E2BH::WritesOnR(H::Whole, true));
    // E reads the queue's room before its half only when its half acquires it.
    CHECK(E2BH::EChecksQueueRoom(false));
    CHECK_FALSE(E2BH::EChecksQueueRoom(true));
    // The order of Vulkan::RenderHalves::Phase.
    CHECK(static_cast<int>(H::Whole) == 0);
    CHECK(static_cast<int>(H::E) == 1);
    CHECK(static_cast<int>(H::R) == 2);
}

namespace {
constexpr std::size_t kStages = 5;
using Record = E2BH::BufferDrawRecord<kStages>;

struct Call {
    std::string kind;
    std::uint32_t first{};
    std::vector<std::uint64_t> a, b, c, d;
    bool operator==(const Call&) const = default;
};

/// The runtime's command sink, as a list of calls.
struct Sink {
    std::vector<Call> calls;
    void IndexBind(std::uint64_t handle, std::uint64_t offset, std::uint32_t type) {
        calls.push_back({"index", type, {handle}, {offset}, {}, {}});
    }
    void VertexBuffers(std::uint32_t first, std::span<const std::uint64_t> handles,
                       std::span<const std::uint64_t> offsets) {
        calls.push_back({"vertex", first, {handles.begin(), handles.end()}, {offsets.begin(), offsets.end()}, {}, {}});
    }
    void VertexBuffersExt(std::uint32_t first, std::span<const std::uint64_t> handles,
                          std::span<const std::uint64_t> offsets, std::span<const std::uint64_t> sizes,
                          std::span<const std::uint64_t> strides) {
        calls.push_back({"vertex-ext", first, {handles.begin(), handles.end()}, {offsets.begin(), offsets.end()},
                         {sizes.begin(), sizes.end()}, {strides.begin(), strides.end()}});
    }
};

std::vector<std::vector<std::uint64_t>> StageEntries(const Record& record, std::size_t stage) {
    std::vector<std::vector<std::uint64_t>> out;
    const std::uint32_t count = record.EmitStage(stage, [&](std::uint64_t h, std::uint64_t a, std::uint64_t o,
                                                            std::uint64_t s) { out.push_back({h, a, o, s}); });
    REQUIRE(count == out.size());
    return out;
}

/// One draw's buffer side: `stage_entries[stage]` descriptors per stage (values from `seed`), and the geometry.
void FillDraw(Record& record, std::uint64_t seed, const std::array<std::uint32_t, kStages>& stage_entries) {
    record.Clear();
    for (std::size_t stage = 0; stage < kStages; ++stage) {
        record.BeginStage(stage);
        for (std::uint32_t i = 0; i < stage_entries[stage]; ++i) {
            record.AddDescriptor(seed * 1000 + stage * 100 + i, seed * 7 + i, i * 256, 64 + i);
        }
        record.EndStage(stage);
    }
}
} // namespace

TEST_CASE("e2_buffer_handoff: a record keeps each stage's descriptors in bind order, stages apart", "[e2-buffer-handoff]") {
    Record record;
    record.Reserve(64);
    // Stages 0, 3 and 4 bind; 1 and 2 bind nothing (an empty range, not the next stage's entries).
    FillDraw(record, 1, {3, 0, 0, 2, 1});
    CHECK(record.DescriptorCount() == 6);
    CHECK(record.Stage(0).begin == 0);
    CHECK(record.Stage(0).count == 3);
    CHECK(record.Stage(1).count == 0);
    CHECK(record.Stage(2).count == 0);
    CHECK(record.Stage(3).begin == 3);
    CHECK(record.Stage(3).count == 2);
    CHECK(record.Stage(4).begin == 5);
    CHECK(record.Stage(4).count == 1);
    CHECK(StageEntries(record, 0) ==
          std::vector<std::vector<std::uint64_t>>{{1000, 7, 0, 64}, {1001, 8, 256, 65}, {1002, 9, 512, 66}});
    CHECK(StageEntries(record, 1).empty());
    CHECK(StageEntries(record, 3) == std::vector<std::vector<std::uint64_t>>{{1300, 7, 0, 64}, {1301, 8, 256, 65}});
    CHECK(StageEntries(record, 4) == std::vector<std::vector<std::uint64_t>>{{1400, 7, 0, 64}});
}

TEST_CASE("e2_buffer_handoff: sparse vertex binds and the index bind replay as the runtime made them", "[e2-buffer-handoff]") {
    Record record;
    record.Clear();
    // Bindings 0-1 and 5 (two calls, as BindHostVertexBuffers flushes a gap), then 9 alone.
    const std::vector<std::uint64_t> h01{11, 12}, o01{0, 16}, s01{100, 200}, t01{8, 12};
    const std::vector<std::uint64_t> h5{15}, o5{32}, s5{300}, t5{16};
    const std::vector<std::uint64_t> h9{19}, o9{48}, s9{400}, t9{20};
    REQUIRE(record.BindVertexRun(0, h01, o01, s01, t01, true));
    REQUIRE(record.BindVertexRun(5, h5, o5, s5, t5, true));
    record.BindIndex(77, 1024, 1);
    REQUIRE(record.BindVertexRun(9, h9, o9, s9, t9, true));
    CHECK(record.RunCount() == 3);
    Sink sink;
    record.EmitGeometry(sink);
    REQUIRE(sink.calls.size() == 4);
    CHECK(sink.calls[0] == Call{"index", 1, {77}, {1024}, {}, {}});
    CHECK(sink.calls[1] == Call{"vertex-ext", 0, h01, o01, s01, t01});
    CHECK(sink.calls[2] == Call{"vertex-ext", 5, h5, o5, s5, t5});
    CHECK(sink.calls[3] == Call{"vertex-ext", 9, h9, o9, s9, t9});

    // Without extended dynamic state: handles and offsets only.
    record.Clear();
    REQUIRE(record.BindVertexRun(2, h01, o01, {}, {}, false));
    Sink plain;
    record.EmitGeometry(plain);
    REQUIRE(plain.calls.size() == 1);
    CHECK(plain.calls[0] == Call{"vertex", 2, h01, o01, {}, {}});

    // The last index bind of a draw is the one it uses; a draw with no geometry replays nothing.
    record.Clear();
    record.BindIndex(1, 0, 0);
    record.BindIndex(2, 64, 1);
    Sink last;
    record.EmitGeometry(last);
    REQUIRE(last.calls.size() == 1);
    CHECK(last.calls[0] == Call{"index", 1, {2}, {64}, {}, {}});
    record.Clear();
    Sink none;
    record.EmitGeometry(none);
    CHECK(none.calls.empty());
}

TEST_CASE("e2_buffer_handoff: a record refuses more vertex bindings than it holds, keeping what it had", "[e2-buffer-handoff]") {
    Record record;
    record.Clear();
    std::vector<std::uint64_t> handles(E2BH::kVertexBindings, 3), offsets(E2BH::kVertexBindings, 0);
    REQUIRE(record.BindVertexRun(0, handles, offsets, offsets, offsets, true));
    const std::vector<std::uint64_t> one{4}, zero{0};
    CHECK_FALSE(record.BindVertexRun(0, one, zero, zero, zero, true));
    CHECK(record.RunCount() == 1);
    // Mismatched spans are refused too (never read past one of them).
    record.Clear();
    const std::vector<std::uint64_t> two{1, 2};
    CHECK_FALSE(record.BindVertexRun(0, two, zero, two, two, true));
    CHECK_FALSE(record.BindVertexRun(0, two, two, zero, two, true));
    CHECK(record.RunCount() == 0);
    // An empty call keeps nothing and is not a refusal.
    CHECK(record.BindVertexRun(0, {}, {}, {}, {}, true));
    CHECK(record.RunCount() == 0);
}

TEST_CASE("e2_buffer_handoff: slots reuse their records with nothing of the previous draw left", "[e2-buffer-handoff]") {
    // Two ring places, draws alternating between them: a draw with less than the slot's previous one must not replay the
    // previous one's descriptors, index or vertex binds.
    std::array<Record, 2> slots;
    for (Record& slot : slots) {
        slot.Reserve(16);
    }
    const std::vector<std::uint64_t> h{5, 6, 7}, o{1, 2, 3};
    FillDraw(slots[0], 1, {4, 4, 4, 4, 4});
    slots[0].BindIndex(9, 0, 1);
    REQUIRE(slots[0].BindVertexRun(0, h, o, o, o, true));
    FillDraw(slots[1], 2, {1, 0, 0, 0, 0});
    // Slot 0's next draw has one active stage (2, the buffer cache visits only the pipeline's stages) binding one uniform,
    // and no geometry.
    slots[0].Clear();
    slots[0].BeginStage(2);
    slots[0].AddDescriptor(3200, 21, 0, 64);
    slots[0].EndStage(2);
    REQUIRE(slots[0].DescriptorCount() == 1);
    for (std::size_t stage = 0; stage < kStages; ++stage) {
        REQUIRE(slots[0].Stage(stage).count == (stage == 2 ? 1u : 0u));
    }
    CHECK(StageEntries(slots[0], 2) == std::vector<std::vector<std::uint64_t>>{{3200, 21, 0, 64}});
    Sink sink;
    slots[0].EmitGeometry(sink);
    CHECK(sink.calls.empty());
    CHECK_FALSE(slots[0].Index().valid);
    // The other slot kept its own draw.
    CHECK(StageEntries(slots[1], 0) == std::vector<std::vector<std::uint64_t>>{{2000, 14, 0, 64}});
}

TEST_CASE("e2_buffer_handoff: after the first draws a record allocates nothing", "[e2-buffer-handoff]") {
    Record record;
    record.Reserve(8);
    // Warm-up: the largest draw of the session grows the descriptors once.
    FillDraw(record, 1, {10, 10, 10, 10, 10});
    const std::size_t capacity = record.DescriptorCapacity();
    REQUIRE(capacity >= 50);
    const std::vector<std::uint64_t> h{1, 2}, o{0, 0};
    for (std::uint64_t draw = 0; draw < 1000; ++draw) {
        const auto n = static_cast<std::uint32_t>(draw % 11);
        FillDraw(record, draw, {n, 10 - n, n, 0, 10});
        REQUIRE(record.BindVertexRun(static_cast<std::uint32_t>(draw % 30), h, o, o, o, true));
        record.BindIndex(draw, draw, 1);
        // Clear keeps the memory: the capacity never moves (no allocation, no release).
        REQUIRE(record.DescriptorCapacity() == capacity);
    }
}

namespace {
/// A buffer whose destruction is logged by id (move-only, like the API's buffers).
struct ModelBuffer {
    int id{};
    std::shared_ptr<std::vector<int>> destroyed;
    ModelBuffer(int id_, std::shared_ptr<std::vector<int>> log) : id{id_}, destroyed{std::move(log)} {}
    ModelBuffer(ModelBuffer&& other) noexcept : id{other.id}, destroyed{std::move(other.destroyed)} {}
    ModelBuffer& operator=(ModelBuffer&& other) noexcept {
        if (this != &other) {
            Release();
            id = other.id;
            destroyed = std::move(other.destroyed);
        }
        return *this;
    }
    ModelBuffer(const ModelBuffer&) = delete;
    ModelBuffer& operator=(const ModelBuffer&) = delete;
    ~ModelBuffer() {
        Release();
    }
    void Release() {
        if (destroyed) {
            destroyed->push_back(id);
            destroyed.reset();
        }
    }
};

/// The synthetic clocks: the packets R played, the open GPU tick (what E records into now) and the last tick the GPU
/// completed. `on_played`: R's progress made at the moment E looks at it (R records, then publishes played).
struct Clock {
    std::uint64_t played{};
    std::uint64_t open_tick{1};
    std::uint64_t gpu_done{};
    std::uint64_t played_reads{};
    std::vector<std::pair<std::uint64_t, std::uint64_t>> on_played; // (played, open tick) R reaches at the next look

    auto Played() {
        return [this] {
            ++played_reads;
            if (!on_played.empty()) {
                played = on_played.front().first;
                open_tick = on_played.front().second;
                on_played.erase(on_played.begin());
            }
            return played;
        };
    }
    auto Tick() {
        return [this] { return open_tick; };
    }
    auto IsFree() {
        return [this](std::uint64_t tick) { return gpu_done >= tick; };
    }
};
using Retention = E2BH::RenderBufferRetention<ModelBuffer>;
using State = Retention::State;
} // namespace

TEST_CASE("e2_buffer_handoff: a deleted buffer outlives R and a GPU more than 20 frames late, then goes", "[e2-buffer-handoff]") {
    auto log = std::make_shared<std::vector<int>>();
    Clock clock;
    Retention retention;
    // E deletes buffer 1 with packets up to 10 posted and R at 4: it may be cited by packets 5 to 10.
    clock.played = 4;
    clock.open_tick = 3;
    retention.Retain(ModelBuffer{1, log}, 10, clock.Played(), clock.Tick());
    CHECK(retention.Count(State::WaitingRender) == 1);
    // 25 frame ends with R stuck below packet 10 (the GPU done with everything recorded so far): kept.
    for (int frame = 0; frame < 25; ++frame) {
        clock.played = 4 + static_cast<std::uint64_t>(frame % 6); // R moves, never reaching 10
        clock.gpu_done = clock.open_tick + 5;
        const auto collected = retention.Collect(clock.Played(), clock.Tick(), clock.IsFree());
        REQUIRE(collected.destroyed == 0);
        REQUIRE(collected.to_gpu == 0);
    }
    CHECK(log->empty());
    CHECK(retention.Count(State::WaitingRender) == 1);
    // R plays packet 10 in tick 7 and publishes it while E looks: the tick is the one after R's progress.
    clock.gpu_done = 0;
    clock.on_played.push_back({10, 7});
    auto collected = retention.Collect(clock.Played(), clock.Tick(), clock.IsFree());
    CHECK(collected.to_gpu == 1);
    CHECK(collected.destroyed == 0);
    CHECK(retention.Count(State::WaitingGpu) == 1);
    // A GPU late by more than 20 frames: tick 7 stays busy while R runs far ahead.
    clock.gpu_done = 6;
    for (int frame = 0; frame < 30; ++frame) {
        clock.played += 3;
        clock.open_tick += 1;
        collected = retention.Collect(clock.Played(), clock.Tick(), clock.IsFree());
        REQUIRE(collected.destroyed == 0);
    }
    CHECK(log->empty());
    // Tick 7 completes: destroyed at the next collection, once.
    clock.gpu_done = 7;
    collected = retention.Collect(clock.Played(), clock.Tick(), clock.IsFree());
    CHECK(collected.destroyed == 1);
    CHECK(*log == std::vector<int>{1});
    CHECK(retention.Size() == 0);
    CHECK(retention.Collect(clock.Played(), clock.Tick(), clock.IsFree()).destroyed == 0);
}

TEST_CASE("e2_buffer_handoff: the GPU tick is read after R's progress, never before", "[e2-buffer-handoff]") {
    auto log = std::make_shared<std::vector<int>>();
    Clock clock;
    Retention retention;
    // R is behind (played 2 < 5) when E deletes; at the frame end R records packet 5 into tick 9 and publishes it played
    // while E looks. A tick read before that look (8) would free the buffer while tick 9's commands still cite it.
    clock.played = 2;
    clock.open_tick = 8;
    retention.Retain(ModelBuffer{1, log}, 5, clock.Played(), clock.Tick());
    clock.on_played.push_back({5, 9});
    clock.gpu_done = 8;
    const auto collected = retention.Collect(clock.Played(), clock.Tick(), clock.IsFree());
    CHECK(collected.to_gpu == 1);
    CHECK(collected.destroyed == 0);
    CHECK(log->empty());
    clock.gpu_done = 9;
    CHECK(retention.Collect(clock.Played(), clock.Tick(), clock.IsFree()).destroyed == 1);
    CHECK(*log == std::vector<int>{1});

    // The same at the deletion: R caught up while E looks (played reaches the retire packet), recorded in tick 4.
    clock.played = 6;
    clock.open_tick = 3;
    clock.gpu_done = 3;
    clock.on_played.push_back({7, 4});
    retention.Retain(ModelBuffer{2, log}, 7, clock.Played(), clock.Tick());
    CHECK(retention.Count(State::WaitingGpu) == 1);
    CHECK(retention.Collect(clock.Played(), clock.Tick(), clock.IsFree()).destroyed == 0);
    clock.gpu_done = 4;
    CHECK(retention.Collect(clock.Played(), clock.Tick(), clock.IsFree()).destroyed == 1);
    CHECK(*log == std::vector<int>{1, 2});
}

TEST_CASE("e2_buffer_handoff: each transition at its boundary, several buffers at once", "[e2-buffer-handoff]") {
    auto log = std::make_shared<std::vector<int>>();
    Clock clock;
    Retention retention;
    // Several buffers whose tick is free all go in the one collection (none skipped by the removal of another).
    clock.played = 9;
    clock.open_tick = 18;
    for (int id = 11; id <= 14; ++id) {
        retention.Retain(ModelBuffer{id, log}, 9, clock.Played(), clock.Tick());
    }
    clock.gpu_done = 18;
    CHECK(retention.Collect(clock.Played(), clock.Tick(), clock.IsFree()).destroyed == 4);
    CHECK(log->size() == 4);
    CHECK(retention.Size() == 0);
    log->clear();
    clock.gpu_done = 0;
    clock.played = 10;
    clock.open_tick = 20;
    // Caught up at the deletion (played == retire packet): straight to the GPU wait, at the open tick.
    retention.Retain(ModelBuffer{1, log}, 10, clock.Played(), clock.Tick());
    // Inside E's half of packet 11 (not posted yet): waits for R even though R played everything posted.
    retention.Retain(ModelBuffer{2, log}, 11, clock.Played(), clock.Tick());
    // Behind: posted 14, played 10.
    retention.Retain(ModelBuffer{3, log}, 14, clock.Played(), clock.Tick());
    CHECK(retention.Count(State::WaitingGpu) == 1);
    CHECK(retention.Count(State::WaitingRender) == 2);
    // The GPU completed tick 19 only: nothing goes, nothing passes.
    clock.gpu_done = 19;
    auto collected = retention.Collect(clock.Played(), clock.Tick(), clock.IsFree());
    CHECK(collected.to_gpu == 0);
    CHECK(collected.destroyed == 0);
    // R plays 11 (tick 21); tick 20 completes: buffer 1 goes, 2 passes to the GPU wait at tick 21, 3 waits for R.
    clock.played = 11;
    clock.open_tick = 21;
    clock.gpu_done = 20;
    collected = retention.Collect(clock.Played(), clock.Tick(), clock.IsFree());
    CHECK(collected.to_gpu == 1);
    CHECK(collected.destroyed == 1);
    CHECK(*log == std::vector<int>{1});
    CHECK(retention.Count(State::WaitingGpu) == 1);
    CHECK(retention.Count(State::WaitingRender) == 1);
    // R plays 13 (one short of 14), the GPU completes 21: 2 goes, 3 still waits for R.
    clock.played = 13;
    clock.open_tick = 22;
    clock.gpu_done = 21;
    collected = retention.Collect(clock.Played(), clock.Tick(), clock.IsFree());
    CHECK(collected.to_gpu == 0);
    CHECK(collected.destroyed == 1);
    CHECK(*log == std::vector<int>{1, 2});
    CHECK(retention.Count(State::WaitingRender) == 1);
    // R reaches 14 in tick 22 and the GPU is already past it: it passes and goes in the same collection.
    clock.played = 14;
    clock.gpu_done = 22;
    collected = retention.Collect(clock.Played(), clock.Tick(), clock.IsFree());
    CHECK(collected.to_gpu == 1);
    CHECK(collected.destroyed == 1);
    CHECK(*log == std::vector<int>{1, 2, 3});
    CHECK(retention.Size() == 0);
}

TEST_CASE("e2_buffer_handoff: at shutdown, what is left goes only after the render thread stopped and the device idled",
          "[e2-buffer-handoff]") {
    auto log = std::make_shared<std::vector<int>>();
    Clock clock;
    Retention retention;
    clock.played = 3;
    clock.open_tick = 5;
    retention.Retain(ModelBuffer{1, log}, 8, clock.Played(), clock.Tick()); // waiting for R
    clock.played = 8;
    retention.Retain(ModelBuffer{2, log}, 8, clock.Played(), clock.Tick()); // waiting for the GPU
    // Phase 3 (Stop): R plays every posted packet; the frame-end collection still keeps both (GPU not done).
    clock.played = 9;
    CHECK(retention.Collect(clock.Played(), clock.Tick(), clock.IsFree()).destroyed == 0);
    CHECK(log->empty());
    // Phase 4 (WaitIdle): the device is idle; ClearAfterIdle destroys the rest.
    CHECK(retention.ClearAfterIdle() == 2);
    CHECK(log->size() == 2);
    CHECK(retention.Size() == 0);
    CHECK(retention.ClearAfterIdle() == 0);
}

TEST_CASE("e2_buffer_handoff: the Render thread line part, empty with off, inactive without the render thread",
          "[e2-buffer-handoff]") {
    E2BH::Counters counters;
    E2BH::Counters::Add(counters.records, 200);
    E2BH::Counters::Add(counters.descriptors, 1000);
    E2BH::Counters::Add(counters.refused, 1);
    E2BH::Counters::Add(counters.retained, 8);
    E2BH::Counters::Add(counters.to_gpu, 6);
    E2BH::Counters::Add(counters.destroyed, 4);
    const E2BH::Snapshot window = counters.Take();
    CHECK(E2BH::FormatLine(window, 2.0, E2BH::Mode::Off, true, 1, 2).empty());
    CHECK(E2BH::FormatLine(window, 2.0, E2BH::Mode::On, false, 1, 2) ==
          "; e2_buffer_handoff=on: inactive (render_thread is not on)");
    CHECK(E2BH::FormatLine(window, 2.0, E2BH::Mode::On, true, 1, 2) ==
          "; e2_buffer_handoff=on: draws with a buffer record 100/s (descriptors written by R 500/s), record faults "
          "(must be 0) 1; deleted buffers retained 4/s, passed by R 3/s, destroyed with their tick free 2/s, "
          "waiting now for R 1, for the GPU 2");
    // Taken: the next window starts at zero and still says its zeros; the shutdown clear is said only when it ran.
    E2BH::Counters::Add(counters.cleared, 3);
    const E2BH::Snapshot next = counters.Take();
    CHECK(next.records == 0);
    CHECK(next.refused == 0);
    CHECK(next.retained == 0);
    CHECK(E2BH::FormatLine(next, 1.0, E2BH::Mode::On, true, 0, 0) ==
          "; e2_buffer_handoff=on: draws with a buffer record 0/s (descriptors written by R 0/s), record faults "
          "(must be 0) 0; deleted buffers retained 0/s, passed by R 0/s, destroyed with their tick free 0/s, "
          "waiting now for R 0, for the GPU 0, cleared after the device idled 3");
}

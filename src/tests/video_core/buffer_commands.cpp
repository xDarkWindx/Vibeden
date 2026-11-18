// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 29 (PD-2 E1, policy buffer_commands): video_core/buffer_commands.h, the buffer side's commands by
// value: encode and replay of every kind, the order against callers outside the packet (the scheduler's gate), the capacity
// policy, a randomised sequence against the direct order, and the verify comparator. Run by tools/frame-stats-harness (-O2,
// ThreadSanitizer, ASan+UBSan) and its buffer-commands-mutants.py.

#include <array>
#include <cstdint>
#include <random>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <atomic>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/buffer_commands.h"

namespace {
namespace B = VideoCommon::BufferCommands;
using u64 = std::uint64_t;
using u32 = std::uint32_t;

// One call of the interface, as data, so that a test can apply it to any party (the packet, a Describer, an executor).
struct Op {
    B::Kind kind{};
    u64 handle{};
    u64 other{};
    u64 offset{};
    u64 size{};
    u32 index{};
    u32 word{};
    bool flag{};
    std::vector<B::Copy> copies;
    std::array<std::vector<u64>, 4> arrays;

    template <class Sink>
    void Apply(Sink& sink) const {
        switch (kind) {
        case B::Kind::OutsideRenderPass:
            sink.OutsideRenderPass();
            break;
        case B::Kind::CopyInOrder:
            sink.CopyInOrder(handle, other, flag, copies);
            break;
        case B::Kind::CopyReordered:
            sink.CopyReordered(handle, other, copies);
            break;
        case B::Kind::PreCopyBarrier:
            sink.PreCopyBarrier();
            break;
        case B::Kind::PostCopyBarrier:
            sink.PostCopyBarrier();
            break;
        case B::Kind::ClearBuffer:
            sink.ClearBuffer(handle, static_cast<u32>(offset), size, word);
            break;
        case B::Kind::FillWhole:
            sink.FillWhole(handle);
            break;
        case B::Kind::IndexBind:
            sink.IndexBind(handle, offset, word);
            break;
        case B::Kind::IndexBindForget:
            sink.IndexBindForget(handle, offset, word);
            break;
        case B::Kind::VertexBuffer:
            sink.VertexBuffer(index, handle, static_cast<u32>(offset));
            break;
        case B::Kind::VertexBufferExt:
            sink.VertexBufferExt(index, handle, static_cast<u32>(offset), static_cast<u32>(size), word);
            break;
        case B::Kind::VertexBuffers:
            sink.VertexBuffers(index, arrays[0], arrays[1]);
            break;
        case B::Kind::VertexBuffersExt:
            sink.VertexBuffersExt(index, arrays[0], arrays[1], arrays[2], arrays[3]);
            break;
        case B::Kind::TransformFeedback:
            sink.TransformFeedback(index, handle, static_cast<u32>(offset), static_cast<u32>(size));
            break;
        case B::Kind::TransformFeedbacks:
            sink.TransformFeedbacks(arrays[0], arrays[1], arrays[2]);
            break;
        case B::Kind::Count:
            break;
        }
    }
};

// Distinct values in every field, so that a field written into or read from the wrong place shows.
Op Sample(B::Kind kind, u64 seed = 0) {
    Op op;
    op.kind = kind;
    op.handle = 0x1111'0000'0000'0001ull + seed;
    op.other = 0x2222'0000'0000'0002ull + seed;
    op.offset = 0x3330 + seed;
    op.size = 0x4'4440ull + seed;
    op.index = 5 + static_cast<u32>(seed % 7);
    op.word = 0x66 + static_cast<u32>(seed);
    op.flag = (seed % 2) == 0;
    op.copies = {{0x10 + seed, 0x20 + seed, 0x30 + seed}, {0x40 + seed, 0x50 + seed, 0x60 + seed}};
    const std::size_t count = 3 + seed % 3;
    for (std::size_t a = 0; a < op.arrays.size(); ++a) {
        for (std::size_t i = 0; i < count; ++i) {
            op.arrays[a].push_back(0x1000 * (a + 1) + i + seed * 0x100);
        }
    }
    return op;
}

std::vector<u64> Describe(const std::vector<Op>& ops) {
    B::Describer d;
    for (const Op& op : ops) {
        op.Apply(d);
    }
    return {d.Log().begin(), d.Log().end()};
}

// A scheduler as the order needs it: one recorded sequence (in canonical form), and the gate of its entries. A caller
// outside the packet calls Direct(); the executor records through Recorded().
struct FakeScheduler {
    B::Describer recorded;
    B::PendingHook* gate{};
    std::vector<B::FlushReason> gate_reasons;

    // A direct caller (a compute pass, the texture side, a flush): the gate first, then its own record.
    void Direct(const Op& op, B::FlushReason reason = B::FlushReason::SchedulerRecord) {
        if (gate != nullptr) {
            gate_reasons.push_back(reason);
            gate->FlushPending(reason);
        }
        op.Apply(recorded);
    }
};

// The runtime: the stager, and an executor that records into the fake scheduler and arms its gate.
struct Runtime final : B::PendingHook {
    struct Executor {
        FakeScheduler& scheduler;
        Runtime& runtime;
        void Arm() {
            scheduler.gate = &runtime;
        }
        void Disarm() {
            scheduler.gate = nullptr;
        }
        void OutsideRenderPass() { scheduler.recorded.OutsideRenderPass(); }
        void CopyInOrder(u64 s, u64 d, bool b, std::span<const B::Copy> c) { scheduler.recorded.CopyInOrder(s, d, b, c); }
        void CopyReordered(u64 s, u64 d, std::span<const B::Copy> c) { scheduler.recorded.CopyReordered(s, d, c); }
        void PreCopyBarrier() { scheduler.recorded.PreCopyBarrier(); }
        void PostCopyBarrier() { scheduler.recorded.PostCopyBarrier(); }
        void ClearBuffer(u64 d, u32 o, u64 s, u32 v) { scheduler.recorded.ClearBuffer(d, o, s, v); }
        void FillWhole(u64 b) { scheduler.recorded.FillWhole(b); }
        void IndexBind(u64 b, u64 o, u32 t) { scheduler.recorded.IndexBind(b, o, t); }
        void IndexBindForget(u64 b, u64 o, u32 t) { scheduler.recorded.IndexBindForget(b, o, t); }
        void VertexBuffer(u32 i, u64 b, u32 o) { scheduler.recorded.VertexBuffer(i, b, o); }
        void VertexBufferExt(u32 i, u64 b, u32 o, u32 s, u32 st) { scheduler.recorded.VertexBufferExt(i, b, o, s, st); }
        void VertexBuffers(u32 f, std::span<const u64> b, std::span<const u64> o) { scheduler.recorded.VertexBuffers(f, b, o); }
        void VertexBuffersExt(u32 f, std::span<const u64> b, std::span<const u64> o, std::span<const u64> s,
                              std::span<const u64> st) {
            scheduler.recorded.VertexBuffersExt(f, b, o, s, st);
        }
        void TransformFeedback(u32 i, u64 b, u32 o, u32 s) { scheduler.recorded.TransformFeedback(i, b, o, s); }
        void TransformFeedbacks(std::span<const u64> b, std::span<const u64> o, std::span<const u64> s) {
            scheduler.recorded.TransformFeedbacks(b, o, s);
        }
    };

    FakeScheduler& scheduler;
    B::Stager stager;
    Executor executor{scheduler, *this};
    std::vector<B::ReplayResult> results;

    Runtime(FakeScheduler& scheduler_, B::Mode mode) : scheduler{scheduler_}, stager{mode} {}

    void FlushPending(B::FlushReason reason) override {
        Keep(stager.Flush(reason, executor));
    }
    // A site of the runtime: staged inside a scope, recorded directly otherwise (as the Vulkan runtime does).
    void Site(const Op& op) {
        if (stager.Open()) {
            Keep(stager.Stage([&](auto& sink) { op.Apply(sink); }, executor));
            return;
        }
        op.Apply(executor);
    }
    void Begin() {
        stager.Begin(true);
    }
    void End() {
        Keep(stager.End(executor));
    }
    void Keep(const B::ReplayResult& result) {
        if (result.checked) {
            results.push_back(result);
        }
    }
};

constexpr std::array kAllKinds{B::Kind::OutsideRenderPass, B::Kind::CopyInOrder,     B::Kind::CopyReordered,
                               B::Kind::PreCopyBarrier,    B::Kind::PostCopyBarrier, B::Kind::ClearBuffer,
                               B::Kind::FillWhole,         B::Kind::IndexBind,       B::Kind::IndexBindForget,
                               B::Kind::VertexBuffer,      B::Kind::VertexBufferExt, B::Kind::VertexBuffers,
                               B::Kind::VertexBuffersExt,  B::Kind::TransformFeedback, B::Kind::TransformFeedbacks};
static_assert(kAllKinds.size() == B::KindCount);

void ResetStats() {
    B::stats = {};
}
} // namespace

TEST_CASE("buffer commands: every kind survives encode and replay, field by field", "[buffer-commands]") {
    for (const B::Kind kind : kAllKinds) {
        for (u64 seed : {0ull, 1ull, 0xffff'ffffull}) {
            INFO(B::KindName(kind) << " seed " << seed);
            const std::vector<Op> ops{Sample(kind, seed)};
            B::Packet packet;
            ops[0].Apply(packet);
            REQUIRE(packet.Commands().size() == 1);
            CHECK(packet.Commands()[0].kind == kind);
            B::Describer replayed;
            B::Replay(packet, replayed);
            const std::vector<u64> expected = Describe(ops);
            CHECK(std::vector<u64>(replayed.Log().begin(), replayed.Log().end()) == expected);
            CHECK(B::Compare(expected, replayed.Log()).differences == 0);
            // The canonical log replays to itself (verify records the direct result from it).
            B::Describer again;
            B::ReplayLog(expected, again);
            CHECK(std::vector<u64>(again.Log().begin(), again.Log().end()) == expected);
        }
    }
}

TEST_CASE("buffer commands: one packet holds every kind in order; a cleared packet is empty and keeps its capacity",
          "[buffer-commands]") {
    std::vector<Op> ops;
    for (const B::Kind kind : kAllKinds) {
        ops.push_back(Sample(kind, ops.size()));
    }
    for (const B::Kind kind : kAllKinds) { // twice, in reverse: the payload offsets of later commands are not zero
        ops.push_back(Sample(kAllKinds[kAllKinds.size() - 1 - static_cast<std::size_t>(kind)], 40 + ops.size()));
    }
    B::Packet packet;
    for (const Op& op : ops) {
        op.Apply(packet);
    }
    CHECK(packet.Commands().size() == ops.size());
    CHECK(packet.Bytes() == packet.Commands().size() * sizeof(B::Command) + packet.Payload().size() * 8);
    B::Describer replayed;
    B::Replay(packet, replayed);
    CHECK(B::Compare(Describe(ops), replayed.Log()).differences == 0);
    CHECK(std::vector<u64>(replayed.Log().begin(), replayed.Log().end()) == Describe(ops));
    const u64 grows = packet.Grows();
    CHECK(grows > 0);
    packet.Clear();
    CHECK(packet.Empty());
    CHECK(packet.Payload().empty());
    for (const Op& op : ops) { // the same draw again: no growth
        op.Apply(packet);
    }
    CHECK(packet.Grows() == grows);
}

TEST_CASE("buffer commands: growth of the records and of the payload is counted, and a warm packet does not grow",
          "[buffer-commands]") {
    B::Packet records;
    for (int i = 0; i < 100; ++i) { // records only: no payload
        records.PostCopyBarrier();
    }
    CHECK(records.Payload().empty());
    const u64 record_grows = records.Grows();
    CHECK(record_grows > 0);
    records.Clear();
    for (int i = 0; i < 100; ++i) {
        records.PostCopyBarrier();
    }
    CHECK(records.Grows() == record_grows);
    B::Packet payload;
    payload.CopyInOrder(1, 2, true, std::vector<B::Copy>(1000, B::Copy{1, 2, 3}));
    const u64 one = payload.Grows(); // the record vector and the payload vector each grew once
    CHECK(one == 2);
    payload.Clear();
    payload.CopyInOrder(1, 2, true, std::vector<B::Copy>(1000, B::Copy{1, 2, 3}));
    CHECK(payload.Grows() == one);
    payload.CopyInOrder(1, 2, true, std::vector<B::Copy>(4000, B::Copy{1, 2, 3}));
    CHECK(payload.Grows() > one);
}

TEST_CASE("buffer commands: binding arrays of different lengths are refused", "[buffer-commands]") {
    B::Packet packet;
    const std::vector<u64> three{1, 2, 3};
    const std::vector<u64> two{1, 2};
    CHECK_THROWS_AS(packet.VertexBuffers(0, three, two), std::invalid_argument);
    CHECK_THROWS_AS(packet.VertexBuffersExt(0, three, three, three, two), std::invalid_argument);
    CHECK_THROWS_AS(packet.TransformFeedbacks(three, two, three), std::invalid_argument);
    CHECK(packet.Empty());
    // Through the stager: the gate armed for the refused call is cleared by the next gated entry, nothing is recorded.
    FakeScheduler scheduler;
    Runtime runtime{scheduler, B::Mode::Staged};
    runtime.Begin();
    Op bad = Sample(B::Kind::VertexBuffers);
    bad.arrays[1].pop_back();
    CHECK_THROWS_AS(runtime.Site(bad), std::invalid_argument);
    CHECK(scheduler.gate == &runtime);
    scheduler.Direct(Sample(B::Kind::FillWhole));
    CHECK(scheduler.gate == nullptr);
    runtime.End();
    CHECK(std::vector<u64>(scheduler.recorded.Log().begin(), scheduler.recorded.Log().end()) ==
          Describe({Sample(B::Kind::FillWhole)}));
    ResetStats();
}

TEST_CASE("buffer commands: a staged scope records what direct records, in the same order, direct callers included",
          "[buffer-commands]") {
    // The draw: staged calls, then a compute pass recorded direct, more staged calls, a render pass request (direct, gated),
    // a last staged call; the scope ends.
    const auto run = [](B::Mode mode, FakeScheduler& scheduler) {
        Runtime runtime{scheduler, mode};
        runtime.Site(Sample(B::Kind::FillWhole, 1)); // outside a scope: always direct
        runtime.Begin();
        runtime.Site(Sample(B::Kind::OutsideRenderPass, 2));
        runtime.Site(Sample(B::Kind::CopyInOrder, 3));
        runtime.Site(Sample(B::Kind::IndexBind, 4));
        scheduler.Direct(Sample(B::Kind::ClearBuffer, 5), B::FlushReason::ComputePass);
        runtime.Site(Sample(B::Kind::VertexBuffersExt, 6));
        runtime.Site(Sample(B::Kind::PostCopyBarrier, 7));
        scheduler.Direct(Sample(B::Kind::OutsideRenderPass, 8), B::FlushReason::SchedulerRenderPass);
        runtime.Site(Sample(B::Kind::TransformFeedbacks, 9));
        runtime.End();
        scheduler.Direct(Sample(B::Kind::PreCopyBarrier, 10)); // after the scope: no gate
        return runtime.results;
    };
    FakeScheduler direct;
    ResetStats();
    run(B::Mode::Direct, direct);
    CHECK(direct.gate_reasons.empty());
    CHECK(B::stats.scopes == 0);
    for (const B::Mode mode : {B::Mode::Staged, B::Mode::Verify}) {
        INFO(B::ModeName(mode));
        ResetStats();
        FakeScheduler staged;
        const auto results = run(mode, staged);
        CHECK(std::vector<u64>(staged.recorded.Log().begin(), staged.recorded.Log().end()) ==
              std::vector<u64>(direct.recorded.Log().begin(), direct.recorded.Log().end()));
        CHECK(staged.gate == nullptr);
        // Two direct callers met a pending packet; the one after the scope did not.
        CHECK(staged.gate_reasons ==
              std::vector<B::FlushReason>{B::FlushReason::ComputePass, B::FlushReason::SchedulerRenderPass});
        CHECK(B::stats.scopes == 1);
        CHECK(B::stats.scopes_staged == 1);
        CHECK(B::stats.replays == 3);
        CHECK(B::stats.commands == 6);
        CHECK(B::stats.forced[static_cast<std::size_t>(B::FlushReason::ComputePass)] == 1);
        CHECK(B::stats.forced[static_cast<std::size_t>(B::FlushReason::SchedulerRenderPass)] == 1);
        CHECK(B::stats.forced[static_cast<std::size_t>(B::FlushReason::Full)] == 0);
        if (mode == B::Mode::Verify) {
            REQUIRE(results.size() == 3);
            for (const auto& result : results) {
                CHECK(result.comparison.differences == 0);
            }
            CHECK(B::stats.verify_commands == 6);
            CHECK(B::stats.verify_differences == 0);
        } else {
            CHECK(results.empty());
            CHECK(B::stats.verify_commands == 0);
        }
    }
    ResetStats();
}

TEST_CASE("buffer commands: a gate that is not cleared before the replay, or a scope that does not replay, shows",
          "[buffer-commands]") {
    // Scope end without anything pending: no replay, the gate stays clear; a scope of a direct runtime is never open.
    FakeScheduler scheduler;
    Runtime direct{scheduler, B::Mode::Direct};
    direct.Begin();
    CHECK_FALSE(direct.stager.Open());
    Runtime staged{scheduler, B::Mode::Staged};
    staged.Begin();
    CHECK(staged.stager.Open());
    CHECK(scheduler.gate == nullptr);
    staged.Site(Sample(B::Kind::VertexBuffer, 1));
    CHECK(scheduler.gate == &staged);
    CHECK(staged.stager.Pending());
    CHECK(scheduler.recorded.Empty());
    staged.End();
    CHECK_FALSE(staged.stager.Open());
    CHECK_FALSE(staged.stager.Pending());
    CHECK(scheduler.gate == nullptr);
    CHECK(scheduler.recorded.Log() .size() == Describe({Sample(B::Kind::VertexBuffer, 1)}).size());
    staged.End(); // a second end is a no-op
    CHECK(scheduler.recorded.Log().size() == Describe({Sample(B::Kind::VertexBuffer, 1)}).size());
    ResetStats();
}

TEST_CASE("buffer commands: a full packet is replayed before the next append, in order, and counted",
          "[buffer-commands]") {
    ResetStats();
    FakeScheduler staged_scheduler;
    FakeScheduler direct_scheduler;
    Runtime staged{staged_scheduler, B::Mode::Staged};
    Runtime direct{direct_scheduler, B::Mode::Direct};
    std::vector<Op> ops;
    for (std::size_t i = 0; i < B::kFlushCommands * 2 + 5; ++i) {
        ops.push_back(Sample(kAllKinds[i % kAllKinds.size()], i));
    }
    staged.Begin();
    direct.Begin();
    for (const Op& op : ops) {
        staged.Site(op);
        direct.Site(op);
        CHECK(staged.stager.GetPacket().Commands().size() <= B::kFlushCommands);
    }
    staged.End();
    CHECK(std::vector<u64>(staged_scheduler.recorded.Log().begin(), staged_scheduler.recorded.Log().end()) ==
          std::vector<u64>(direct_scheduler.recorded.Log().begin(), direct_scheduler.recorded.Log().end()));
    CHECK(B::stats.forced[static_cast<std::size_t>(B::FlushReason::Full)] == 2);
    CHECK(B::stats.replays == 3);
    CHECK(B::stats.commands == ops.size());
    // The payload limit alone also replays: big vertex arrays.
    ResetStats();
    FakeScheduler big_scheduler;
    Runtime big{big_scheduler, B::Mode::Staged};
    Op wide = Sample(B::Kind::VertexBuffersExt);
    for (auto& array : wide.arrays) {
        array.assign(4096, 7);
    }
    big.Begin();
    std::size_t appended = 0;
    while (B::stats.forced[static_cast<std::size_t>(B::FlushReason::Full)] == 0) {
        big.Site(wide);
        ++appended;
        REQUIRE(appended < B::kFlushCommands);
    }
    CHECK(appended == B::kFlushPayloadWords / (4 * 4096 + 0) + 1);
    big.End();
    CHECK(big_scheduler.recorded.Log().size() == Describe(std::vector<Op>(appended, wide)).size());
    ResetStats();
}

TEST_CASE("buffer commands: randomised draws with direct callers between staged calls record the direct sequence",
          "[buffer-commands]") {
    std::mt19937_64 rng{0x5eed'e1};
    const auto random_op = [&] {
        const auto kind = kAllKinds[rng() % kAllKinds.size()];
        Op op = Sample(kind, rng() % 1000);
        op.handle = rng();
        op.other = rng();
        op.offset = rng() & 0xffff'ffff;
        op.size = rng();
        op.word = static_cast<u32>(rng());
        op.flag = (rng() & 1) != 0;
        op.copies.resize(rng() % 9); // zero copies included
        for (auto& copy : op.copies) {
            copy = {rng(), rng(), rng()};
        }
        const std::size_t count = rng() % 33; // up to NUM_VERTEX_BUFFERS + 1
        for (auto& array : op.arrays) {
            array.resize(count);
            for (auto& value : array) {
                value = rng();
            }
        }
        return op;
    };
    for (int round = 0; round < 200; ++round) {
        INFO("round " << round);
        // A script: per step a staged site, a direct caller (with a reason) or a scope boundary.
        struct Step {
            int what; // 0 site, 1 direct, 2 begin, 3 end
            Op op;
            B::FlushReason reason;
        };
        std::vector<Step> script;
        const int steps = 1 + static_cast<int>(rng() % 120);
        bool open = false;
        for (int i = 0; i < steps; ++i) {
            const auto roll = rng() % 10;
            if (roll < 6) {
                script.push_back({0, random_op(), {}});
            } else if (roll < 8) {
                script.push_back({1, random_op(), static_cast<B::FlushReason>(rng() % B::FlushReasonCount)});
            } else {
                script.push_back({open ? 3 : 2, {}, {}});
                open = !open;
            }
        }
        if (open) {
            script.push_back({3, {}, {}});
        }
        const auto play = [&](B::Mode mode, FakeScheduler& scheduler) {
            Runtime runtime{scheduler, mode};
            for (const Step& step : script) {
                switch (step.what) {
                case 0:
                    runtime.Site(step.op);
                    break;
                case 1:
                    scheduler.Direct(step.op, step.reason);
                    break;
                case 2:
                    runtime.Begin();
                    break;
                default:
                    runtime.End();
                    break;
                }
            }
            return runtime.results;
        };
        FakeScheduler direct;
        play(B::Mode::Direct, direct);
        for (const B::Mode mode : {B::Mode::Staged, B::Mode::Verify}) {
            FakeScheduler staged;
            const auto results = play(mode, staged);
            REQUIRE(std::vector<u64>(staged.recorded.Log().begin(), staged.recorded.Log().end()) ==
                    std::vector<u64>(direct.recorded.Log().begin(), direct.recorded.Log().end()));
            CHECK(staged.gate == nullptr);
            for (const auto& result : results) {
                CHECK(result.comparison.differences == 0);
            }
        }
    }
    ResetStats();
}

TEST_CASE("buffer commands: the comparator names every kind of difference, and verify records the direct result",
          "[buffer-commands]") {
    const std::vector<Op> base{Sample(B::Kind::CopyInOrder, 1), Sample(B::Kind::VertexBuffersExt, 2),
                               Sample(B::Kind::ClearBuffer, 3), Sample(B::Kind::IndexBind, 4)};
    const std::vector<u64> expected = Describe(base);
    CHECK(B::Compare(expected, expected).differences == 0);
    CHECK(B::Compare(expected, expected).commands == 4);
    const auto differs = [&](std::vector<Op> changed, u32 command, u32 word) {
        const B::Comparison c = B::Compare(expected, Describe(changed));
        CHECK(c.differences == 1);
        REQUIRE(c.kept == 1);
        CHECK(c.first[0].command == command);
        CHECK(c.first[0].word == word);
        return c;
    };
    { // the kind
        auto changed = base;
        changed[2].kind = B::Kind::FillWhole;
        const auto c = differs(changed, 2, 0);
        CHECK(c.first[0].expected == B::Kind::ClearBuffer);
        CHECK(c.first[0].got == B::Kind::FillWhole);
    }
    { // a handle (CopyInOrder: src, dst, barrier, count, copies)
        auto changed = base;
        changed[0].handle ^= 1;
        differs(changed, 0, 1);
        changed = base;
        changed[0].other ^= 1;
        differs(changed, 0, 2);
    }
    { // the flag
        auto changed = base;
        changed[0].flag = !changed[0].flag;
        differs(changed, 0, 3);
    }
    { // a copy's size (payload)
        auto changed = base;
        changed[0].copies[1].size += 1;
        differs(changed, 0, 4 + 3 + 3);
    }
    { // an offset, a size, a value (ClearBuffer: dst, offset, size, value)
        auto changed = base;
        changed[2].offset += 4;
        differs(changed, 2, 2);
        changed = base;
        changed[2].size += 4;
        differs(changed, 2, 3);
        changed = base;
        changed[2].word += 1;
        differs(changed, 2, 4);
    }
    { // a binding stride (payload of VertexBuffersExt: first, count, buffers, offsets, sizes, strides)
        auto changed = base;
        changed[1].arrays[3].back() += 1;
        const u32 count = static_cast<u32>(base[1].arrays[0].size());
        differs(changed, 1, 2 + 4 * count);
        changed = base;
        changed[1].index += 1;
        differs(changed, 1, 1);
    }
    { // the index type
        auto changed = base;
        changed[3].word += 1;
        differs(changed, 3, 3);
    }
    { // a missing command, an extra one, two swapped
        auto missing = base;
        missing.pop_back();
        auto c = B::Compare(expected, Describe(missing));
        CHECK(c.differences == 1);
        CHECK(c.first[0].got == B::Kind::Count);
        CHECK(c.first[0].command == 3);
        auto extra = base;
        extra.push_back(Sample(B::Kind::PostCopyBarrier));
        c = B::Compare(expected, Describe(extra));
        CHECK(c.differences == 1);
        CHECK(c.first[0].expected == B::Kind::Count);
        auto swapped = base;
        std::swap(swapped[2], swapped[3]);
        c = B::Compare(expected, Describe(swapped));
        CHECK(c.differences == 2);
        CHECK(c.kept == 2);
    }
    { // a whole draw wrong: the count and the first four kept
        std::vector<Op> wrong;
        for (const Op& op : base) {
            Op changed = op;
            changed.handle += 1;
            wrong.push_back(changed);
            wrong.push_back(changed);
        }
        const auto c = B::Compare(expected, Describe(wrong));
        CHECK(c.commands == 8);
        CHECK(c.differences == 8);
        CHECK(c.kept == 4);
    }
    { // Verify, with a packet that differs from the direct log: the direct log is what is recorded, and it is counted.
        // The stager is driven as the runtime drives it, with a call that writes something else into the packet than
        // into the direct log (what a wrong encoding does).
        ResetStats();
        FakeScheduler scheduler;
        Runtime runtime{scheduler, B::Mode::Verify};
        runtime.Begin();
        bool first = true;
        runtime.stager.Stage(
            [&](auto& sink) {
                Op op = Sample(B::Kind::VertexBuffer, 1);
                if (first) { // the packet
                    op.offset += 16;
                    first = false;
                }
                op.Apply(sink);
            },
            runtime.executor);
        runtime.End();
        REQUIRE(runtime.results.size() == 1);
        CHECK(runtime.results[0].comparison.differences == 1);
        CHECK(std::vector<u64>(scheduler.recorded.Log().begin(), scheduler.recorded.Log().end()) ==
              Describe({Sample(B::Kind::VertexBuffer, 1)}));
        CHECK(B::stats.verify_differences == 1);
        CHECK(B::stats.verify_differences_total == 1);
        const B::Stats taken = B::stats.Take();
        CHECK(taken.verify_differences == 1);
        CHECK(B::stats.verify_differences == 0);
        CHECK(B::stats.verify_differences_total == 1); // the alarm is never taken
        ResetStats();
    }
}

TEST_CASE("buffer commands: staged and verify refuse draw_sides=parallel; the line says the mode and the counts",
          "[buffer-commands]") {
    CHECK(B::EffectiveMode(B::Mode::Direct, false) == B::Mode::Direct);
    CHECK(B::EffectiveMode(B::Mode::Staged, false) == B::Mode::Staged);
    CHECK(B::EffectiveMode(B::Mode::Verify, false) == B::Mode::Verify);
    CHECK(B::EffectiveMode(B::Mode::Staged, true) == B::Mode::Direct);
    CHECK(B::EffectiveMode(B::Mode::Verify, true) == B::Mode::Direct);
    CHECK(B::EffectiveMode(B::Mode::Direct, true) == B::Mode::Direct);

    B::Stats s;
    s.mode = B::Mode::Staged;
    s.scopes = 2000;
    s.scopes_staged = 1000;
    s.commands = 3500;
    s.bytes = 200'000;
    s.replays = 1250;
    s.forced[static_cast<std::size_t>(B::FlushReason::SchedulerRecord)] = 100;
    s.forced[static_cast<std::size_t>(B::FlushReason::Full)] = 10;
    s.verify_commands = 30;
    s.verify_differences = 20;
    s.verify_differences_total = 7;
    s.grows_total = 3;
    const std::string line = B::FormatLine(s, 10.0);
    INFO(line);
    CHECK(line == "Buffer commands (PD-2 E1, draw-path-plan 29, buffer_commands=staged): draws 200/s, staged 100/s; per "
                  "staged draw: commands 3.5, bytes 200.0, replays 1.2; replayed early by caller: scheduler record 10/s, "
                  "render pass 0/s, submit 0/s, scheduler state 0/s, compute pass 0/s, quad index table 0/s, full 1/s; "
                  "packet grows so far 3, dropped after a failed replay 0; verify: commands 3/s, differences 2/s, so far 7 "
                  "(must be 0)");
    s.mode = B::Mode::Direct;
    s.refused_parallel = true;
    CHECK(B::FormatLine(s, 10.0).starts_with(
        "Buffer commands (PD-2 E1, draw-path-plan 29, buffer_commands=direct, refused with draw_sides=parallel: ran direct): "));
    B::Stats taken = s.Take();
    CHECK(taken.scopes == 2000);
    CHECK(s.scopes == 0);
    CHECK(s.forced == std::array<std::uint64_t, B::FlushReasonCount>{});
    CHECK(s.verify_commands == 0);
    CHECK(s.verify_differences_total == 7);
    CHECK(s.grows_total == 3);
    CHECK(s.mode == B::Mode::Direct);
    CHECK(s.refused_parallel);
    for (std::size_t kind = 0; kind < B::KindCount; ++kind) {
        CHECK(std::string{B::KindName(static_cast<B::Kind>(kind))} != "?");
    }
    CHECK(std::string{B::KindName(B::Kind::Count)} == "?");
}

TEST_CASE("buffer commands: a detached scope hands its commands over unreplayed; their replay elsewhere records the direct "
          "sequence; a replay in progress is not pending",
          "[buffer-commands]") {
    // docs/draw-path-plan.md 29 (PD-2 E4b): E's half detaches, the render thread replays at the draw's place.
    const auto draw = [](Runtime& runtime) {
        runtime.Site(Sample(B::Kind::CopyInOrder, 1));
        runtime.Site(Sample(B::Kind::IndexBind, 2));
        runtime.Site(Sample(B::Kind::PostCopyBarrier, 3));
    };
    FakeScheduler direct;
    {
        Runtime runtime{direct, B::Mode::Direct};
        draw(runtime);
    }
    FakeScheduler staged;
    Runtime runtime{staged, B::Mode::Staged};
    runtime.Begin();
    draw(runtime);
    CHECK(runtime.stager.Pending());
    B::Packet out;
    out.FillWhole(99); // stale content: emptied by the detach
    CHECK(runtime.stager.Detach(out, runtime.executor));
    CHECK(staged.recorded.Log().empty()); // nothing replayed on E
    CHECK(staged.gate == nullptr);        // the gate is disarmed
    CHECK_FALSE(runtime.stager.Pending());
    CHECK_FALSE(runtime.stager.Open());
    B::Replay(out, runtime.executor); // the render thread's replay
    CHECK(std::vector<u64>(staged.recorded.Log().begin(), staged.recorded.Log().end()) ==
          std::vector<u64>(direct.recorded.Log().begin(), direct.recorded.Log().end()));
    // A detach outside a scope hands nothing.
    CHECK_FALSE(runtime.stager.Detach(out, runtime.executor));
    CHECK(out.Empty());
    // A gate reached from inside a replay sees nothing pending (no second replay of the same packet).
    FakeScheduler again;
    Runtime second{again, B::Mode::Staged};
    second.Begin();
    second.Site(Sample(B::Kind::FillWhole, 4));
    // The executor's recorder sees the stager while it replays: Pending() is false then.
    bool pending_during = true;
    struct PeekExecutor : Runtime::Executor {
        bool* flag;
        B::Stager* stager;
        void FillWhole(u64 b) {
            *flag = stager->Pending();
            Runtime::Executor::FillWhole(b);
        }
    } peek{{again, second}, &pending_during, &second.stager};
    (void)second.stager.End(peek);
    CHECK_FALSE(pending_during);
}

TEST_CASE("buffer commands PD2-E1-D1: a replay that throws drops its packet; no prefix is recorded twice", "[buffer-commands]") {
    FakeScheduler scheduler;
    Runtime runtime{scheduler, B::Mode::Staged};
    runtime.Begin();
    runtime.Site(Sample(B::Kind::CopyInOrder, 1));
    runtime.Site(Sample(B::Kind::FillWhole, 2));
    runtime.Site(Sample(B::Kind::PostCopyBarrier, 3));
    struct Throwing : Runtime::Executor {
        void FillWhole(u64) {
            throw std::runtime_error{"device lost"};
        }
    } throwing{{scheduler, runtime}};
    const auto dropped = B::stats.dropped_total;
    CHECK_THROWS(runtime.stager.Flush(B::FlushReason::SchedulerRecord, throwing));
    const std::size_t recorded = scheduler.recorded.Log().size();
    CHECK(recorded != 0); // the prefix before the throw
    CHECK_FALSE(runtime.stager.Pending());
    CHECK(B::stats.dropped_total == dropped + 1);
    runtime.End(); // nothing left to replay: the prefix is not recorded again
    CHECK(scheduler.recorded.Log().size() == recorded);
}

TEST_CASE("buffer commands PD2-E4-B1: E stages, detaches and closes statistics windows while R replays (ThreadSanitizer)",
          "[buffer-commands]") {
    // E owns the Stager and the statistics window (Take); the render thread only replays detached packets with the free
    // Replay, which touches no statistics.
    std::mutex queue_mutex;
    std::deque<B::Packet> queue;
    std::atomic<bool> done{false};
    std::atomic<std::uint64_t> replayed_commands{0};
    std::thread r([&] {
        FakeScheduler render;
        Runtime replayer{render, B::Mode::Staged};
        for (;;) {
            B::Packet packet;
            {
                std::scoped_lock lock{queue_mutex};
                if (queue.empty()) {
                    if (done.load()) {
                        break;
                    }
                    continue;
                }
                packet = std::move(queue.front());
                queue.pop_front();
            }
            replayed_commands.fetch_add(packet.Commands().size());
            B::Replay(packet, replayer.executor);
        }
    });
    FakeScheduler engine;
    Runtime runtime{engine, B::Mode::Staged};
    std::uint64_t staged = 0;
    for (int draw = 0; draw < 3000; ++draw) {
        runtime.Begin();
        runtime.Site(Sample(B::Kind::CopyInOrder, 1));
        runtime.Site(Sample(B::Kind::IndexBind, 2));
        staged += 2;
        B::Packet out;
        (void)runtime.stager.Detach(out, runtime.executor);
        {
            std::scoped_lock lock{queue_mutex};
            queue.push_back(std::move(out));
        }
        if (draw % 100 == 0) {
            (void)B::stats.Take(); // the report's window, closed on E
        }
    }
    done.store(true);
    r.join();
    CHECK(replayed_commands.load() == staged);
    CHECK(engine.recorded.Log().empty());
}

TEST_CASE("buffer commands PD2-E4-B4: a reused slot whose E half failed before its detach exposes nothing of its past",
          "[buffer-commands]") {
    FakeScheduler scheduler;
    Runtime runtime{scheduler, B::Mode::Staged};
    B::SlotCommands slot;
    // Packet 5: the half detached two commands into the slot.
    slot.Begin(5);
    runtime.Begin();
    runtime.Site(Sample(B::Kind::CopyInOrder, 1));
    runtime.Site(Sample(B::Kind::IndexBind, 2));
    CHECK(runtime.stager.Detach(slot.Target(), runtime.executor));
    CHECK(slot.For(5).Commands().size() == 2);
    CHECK(slot.For(6).Empty()); // another packet's commands are never exposed
    // Packet 69 reuses the slot; its half throws before the detach (the VPRS check): nothing is exposed, the old
    // commands are gone.
    slot.Begin(69);
    CHECK(slot.Raw().Empty());
    CHECK(slot.For(69).Empty());
    CHECK(slot.For(5).Empty());
    FakeScheduler render;
    Runtime replayer{render, B::Mode::Staged};
    B::Replay(slot.For(69), replayer.executor);
    CHECK(render.recorded.Log().empty());
    // A later successful use exposes its own.
    slot.Begin(133);
    runtime.Begin();
    runtime.Site(Sample(B::Kind::FillWhole, 3));
    CHECK(runtime.stager.Detach(slot.Target(), runtime.executor));
    CHECK(slot.For(133).Commands().size() == 1);
}

TEST_CASE("buffer commands PD2-E1-D2: an End whose replay throws closes the scope; later sites record directly",
          "[buffer-commands]") {
    FakeScheduler scheduler;
    Runtime runtime{scheduler, B::Mode::Staged};
    runtime.Begin();
    runtime.Site(Sample(B::Kind::FillWhole, 1));
    struct Throwing : Runtime::Executor {
        void FillWhole(u64) {
            throw std::runtime_error{"device lost"};
        }
    } throwing{{scheduler, runtime}};
    CHECK_THROWS(runtime.stager.End(throwing));
    CHECK_FALSE(runtime.stager.Open());
    CHECK_FALSE(runtime.stager.Pending());
    const std::size_t before = scheduler.recorded.Log().size();
    runtime.Site(Sample(B::Kind::IndexBind, 2)); // outside a draw: recorded directly, not into a packet
    CHECK(scheduler.recorded.Log().size() > before);
    CHECK_FALSE(runtime.stager.Pending());
}

TEST_CASE("buffer commands PD2-E4-B2: a grow-only stager never replays from inside a draw; its packet grows", "[buffer-commands]") {
    FakeScheduler scheduler;
    Runtime runtime{scheduler, B::Mode::Staged};
    runtime.stager.SetGrowOnly(true);
    runtime.Begin();
    std::size_t staged = 0;
    while (!runtime.stager.GetPacket().Full()) {
        runtime.Site(Sample(B::Kind::CopyInOrder, staged + 1));
        ++staged;
    }
    runtime.Site(Sample(B::Kind::FillWhole, 999)); // past full: grows, nothing reaches the scheduler
    ++staged;
    CHECK(scheduler.recorded.Log().empty());
    CHECK(scheduler.gate_reasons.empty());
    B::Packet out;
    CHECK(runtime.stager.Detach(out, runtime.executor));
    CHECK(out.Commands().size() == staged);
}

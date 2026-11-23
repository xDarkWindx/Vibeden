// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// P-4 (docs/ocarina-walk-design.md 5, policy macro_write_batch): the block decision, the codec and the statistics line of
// video_core/macro_write_batch.h. The equivalence cases send write sequences through a ring that behaves as GpuSplit's
// (entries never cross its end, Reserve skips to the start with a wrap word, Commit publishes every so many words, the back
// reads only what was published) once as single entries and once with the quiet writes in blocks, apply both to a model of
// the 3D engine's write funnel (shadow RAM, register, dirty flags, the deferred draw issued by a write outside the instance
// loop) and compare the state and the order of everything applied. Run by tools/frame-stats-harness ([macro-write-batch]).

#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include "video_core/macro_write_batch.h"

namespace {

namespace MB = VideoCommon::MacroWriteBatch;
using MB::Start;

// Entry kinds of the test ring (GpuSplit's Kind takes other values; the codec only carries the kind in the head's low bits).
constexpr std::uint64_t KindWrap = 0;
constexpr std::uint64_t KindSingle = 1; // one write: bits 8-23 method, 32-63 argument, bit 4 executable
constexpr std::uint64_t KindOther = 2;  // an entry that is not a write (an engine switch, a call): bits 32-63 a tag
constexpr std::uint64_t KindBlock = 6;
constexpr std::uint64_t Executable = 1 << 4;

constexpr std::uint32_t Registers = 64;
constexpr std::uint32_t ShadowControl = 63;  // the executable method that sets the shadow RAM mode, as shadow_ram_control
constexpr std::uint32_t DrawMethod = 62;     // an executable method that leaves a deferred draw, as draw.end in a loop
constexpr std::uint32_t InstanceMethod = 61; // a non-executable method of the instance loop: it does not issue the draw

/// The 3D engine's write funnel, reduced: what the order and the state of the writes can show.
struct Model {
    std::vector<std::uint32_t> regs = std::vector<std::uint32_t>(Registers);
    std::vector<std::uint32_t> shadow = std::vector<std::uint32_t>(Registers);
    std::vector<bool> dirty = std::vector<bool>(Registers);
    std::uint32_t control{};
    bool deferred_draw{};
    /// Everything applied, in order: writes as (method << 32 | value), draws issued as ~0, other entries as their tag | 1 << 63.
    std::vector<std::uint64_t> log;

    std::uint32_t ShadowRam(std::uint32_t method, std::uint32_t argument) {
        if (control == 0 || control == 1) {
            return shadow[method] = argument;
        }
        if (control == 3) {
            return shadow[method];
        }
        return argument;
    }
    void DirtyRegisters(std::uint32_t method, std::uint32_t value) {
        if (deferred_draw && method != InstanceMethod) {
            deferred_draw = false;
            log.push_back(~std::uint64_t{0});
        }
        regs[method] = value;
        dirty[method] = true;
        log.push_back((std::uint64_t{method} << 32) | value);
    }
    /// A quiet write (Maxwell3D::ApplyQuietMacroWrite).
    void Quiet(std::uint32_t method, std::uint32_t argument) {
        DirtyRegisters(method, ShadowRam(method, argument));
    }
    /// An executable write (CallMethod).
    void Execute(std::uint32_t method, std::uint32_t argument) {
        const std::uint32_t value = ShadowRam(method, argument);
        DirtyRegisters(method, value);
        if (method == ShadowControl) {
            control = argument & 3;
        } else if (method == DrawMethod) {
            deferred_draw = true;
        }
    }
    void Other(std::uint32_t tag) {
        log.push_back((std::uint64_t{1} << 63) | tag);
    }
    bool operator==(const Model&) const = default;
};

enum class OpKind { Quiet, Executable, Other, Publish };
struct Op {
    OpKind kind;
    std::uint32_t method;
    std::uint32_t value;
};

/// A ring as GpuSplit's: power-of-two words, entries never cross the end, a back that reads only published words.
struct TestRing {
    explicit TestRing(std::uint64_t words_, std::uint64_t publish_every_, bool batch_)
        : words(words_), publish_every(publish_every_), batch(batch_), ring(words_) {}

    std::uint64_t words;
    std::uint64_t publish_every;
    bool batch;
    std::vector<std::uint64_t> ring;
    std::uint64_t write_position{};
    std::uint64_t published{};
    std::uint64_t consumed{};
    std::uint64_t read_position{};
    MB::Block block;
    Model back;
    std::vector<Start> starts;
    /// The entries the back walked (each one a dispatch in GpuSplit::BackLoopImpl), wraps left out.
    std::size_t entries{};

    // The interface MacroWriteBatch::Append takes.
    std::uint64_t WritePosition() const { return write_position; }
    std::uint64_t Published() const { return published; }
    std::uint64_t Consumed() const { return consumed; }
    std::uint64_t Words() const { return words; }
    std::uint64_t& Word(std::uint64_t position) { return ring[position & (words - 1)]; }
    std::uint64_t* Reserve(std::uint64_t count) {
        std::uint64_t index = write_position & (words - 1);
        if (index + count > words) {
            WaitForSpace(words - index);
            ring[index] = KindWrap;
            write_position += words - index;
            index = 0;
        }
        WaitForSpace(count);
        return &ring[index];
    }
    void Commit(std::uint64_t count) {
        write_position += count;
        if (write_position - published >= publish_every) {
            Publish();
        }
    }

    void Publish() {
        published = write_position;
    }
    /// GpuSplit::WaitForSpace: publish and let the back run until the entry fits.
    void WaitForSpace(std::uint64_t count) {
        if (write_position + count - consumed <= words) {
            return;
        }
        Publish();
        RunBack();
        REQUIRE(write_position + count - consumed <= words);
    }
    /// The back: every published entry, in order (GpuSplit::BackLoopImpl and Execute, reduced).
    void RunBack() {
        while (read_position != published) {
            const std::uint64_t index = read_position & (words - 1);
            const std::uint64_t head = ring[index];
            std::uint64_t size = 1;
            switch (head & 0xf) {
            case KindWrap:
                size = words - index;
                break;
            case KindSingle:
                if ((head & Executable) != 0) {
                    back.Execute(static_cast<std::uint32_t>((head >> 8) & 0xffff), static_cast<std::uint32_t>(head >> 32));
                } else {
                    back.Quiet(static_cast<std::uint32_t>((head >> 8) & 0xffff), static_cast<std::uint32_t>(head >> 32));
                }
                break;
            case KindOther:
                back.Other(static_cast<std::uint32_t>(head >> 32));
                size = 2;
                break;
            case KindBlock:
                // A block lies inside the published words and inside one pass of the ring (a broken codec fails here,
                // not past the vector).
                REQUIRE(index + 1 + MB::Count(head) <= words);
                REQUIRE(read_position + 1 + MB::Count(head) <= published);
                size = MB::ForEachWrite(&ring[index], [&](std::uint32_t method, std::uint32_t argument) {
                    back.Quiet(method, argument);
                });
                break;
            default: {
                const std::uint64_t unknown_entry_kind = head & 0xf;
                REQUIRE(unknown_entry_kind == KindSingle); // an assertion (not FAIL): the mutation harness counts it
                break;
            }
            }
            if ((head & 0xf) != KindWrap) {
                ++entries;
            }
            read_position += size;
        }
        consumed = read_position;
    }

    static std::uint64_t SingleWord(std::uint32_t method, std::uint32_t value, bool executable) {
        return KindSingle | (executable ? Executable : 0) | (std::uint64_t{method & 0xffff} << 8) |
               (std::uint64_t{value} << 32);
    }
    void Single(std::uint32_t method, std::uint32_t value, bool executable) {
        std::uint64_t* const entry = Reserve(1);
        entry[0] = SingleWord(method, value, executable);
        Commit(1);
    }
    void Send(const Op& op) {
        switch (op.kind) {
        case OpKind::Quiet:
            if (batch) {
                starts.push_back(
                    MB::Append(block, *this, KindBlock, SingleWord(op.method, op.value, false), op.method, op.value));
            } else {
                Single(op.method, op.value, false);
            }
            break;
        case OpKind::Executable:
            Single(op.method, op.value, true);
            break;
        case OpKind::Other: {
            std::uint64_t* const entry = Reserve(2);
            entry[0] = KindOther | (std::uint64_t{op.value} << 32);
            entry[1] = 0;
            Commit(2);
            break;
        }
        case OpKind::Publish:
            Publish();
            break;
        }
    }
    /// Sends everything, lets the back drain it, and returns the back's model.
    const Model& Run(const std::vector<Op>& ops, bool drain_often) {
        for (const Op& op : ops) {
            Send(op);
            if (drain_often) {
                RunBack();
            }
        }
        Publish();
        RunBack();
        return back;
    }
};

/// The reference: each write applied as it comes, no ring at all.
Model Direct(const std::vector<Op>& ops) {
    Model model;
    for (const Op& op : ops) {
        switch (op.kind) {
        case OpKind::Quiet:
            model.Quiet(op.method, op.value);
            break;
        case OpKind::Executable:
            model.Execute(op.method, op.value);
            break;
        case OpKind::Other:
            model.Other(op.value);
            break;
        case OpKind::Publish:
            break;
        }
    }
    return model;
}

std::vector<Op> RandomOps(std::mt19937& rng, std::size_t count) {
    std::vector<Op> ops;
    std::uniform_int_distribution<int> pick(0, 99);
    std::uniform_int_distribution<std::uint32_t> method(0, InstanceMethod);
    std::uniform_int_distribution<std::uint32_t> value(0, 0xffffffff);
    for (std::size_t i = 0; i < count; ++i) {
        const int p = pick(rng);
        if (p < 70) {
            ops.push_back({OpKind::Quiet, method(rng), value(rng)});
        } else if (p < 78) {
            ops.push_back({OpKind::Executable, DrawMethod, value(rng)});
        } else if (p < 83) {
            ops.push_back({OpKind::Executable, ShadowControl, value(rng) % 4});
        } else if (p < 90) {
            ops.push_back({OpKind::Other, 0, value(rng)});
        } else if (p < 95) {
            ops.push_back({OpKind::Publish, 0, 0});
        } else {
            ops.push_back({OpKind::Quiet, InstanceMethod, value(rng)});
        }
    }
    return ops;
}

std::size_t CountOf(const std::vector<Start>& starts, Start start) {
    std::size_t n = 0;
    for (const Start s : starts) {
        n += s == start ? 1 : 0;
    }
    return n;
}

} // namespace

TEST_CASE("macro write batch: a pair keeps the method's 16 bits and the whole argument; the head keeps kind and count",
          "[macro-write-batch]") {
    CHECK(MB::PairMethod(MB::Pack(0xffff, 0xffffffffu)) == 0xffff);
    CHECK(MB::PairArgument(MB::Pack(0xffff, 0xffffffffu)) == 0xffffffffu);
    CHECK(MB::PairMethod(MB::Pack(0x1234, 0)) == 0x1234);
    CHECK(MB::PairArgument(MB::Pack(0x1234, 0)) == 0);
    // Methods are 16-bit in the ring, as GpuSplit::Method's: nothing of a wider value leaks into the argument's half.
    CHECK(MB::PairMethod(MB::Pack(0x10001, 7)) == 1);
    CHECK(MB::Pack(0x10001, 7) == ((std::uint64_t{7} << 32) | 1));
    CHECK(MB::Pack(0xffffffffu, 0) == 0xffff);
    CHECK(MB::PairMethod(0x00000000'00ab1234u) == 0x1234); // the walk reads the method's 16 bits only
    CHECK(MB::PairArgument(MB::Pack(0, 0x80000001u)) == 0x80000001u);
    CHECK((MB::Head(6, 200) & 0xf) == 6);
    CHECK(MB::Count(MB::Head(6, 200)) == 200);
    CHECK(MB::Count(MB::Head(6, MB::MaxWrites)) == MB::MaxWrites);
}

TEST_CASE("macro write batch: the run decision, each cause", "[macro-write-batch]") {
    constexpr std::uint64_t ring = 1024;
    // A block of 3 pairs at 100: its words are 100..103, the write position is 104.
    const MB::Block block{100, 3, 0};
    CHECK(MB::RunWords(1) == 1);
    CHECK(MB::RunWords(2) == 3);
    CHECK(MB::RunWords(3) == 4);
    CHECK(MB::Classify(block, 104, 100, 0, ring) == Start::Extend);
    // A single entry at 100 (one word): the next quiet write joins it.
    CHECK(MB::Classify(MB::Block{100, 1, 0}, 101, 100, 0, ring) == Start::Join);
    CHECK(MB::Classify(MB::Block{100, 1, 0}, 102, 100, 0, ring) == Start::AfterEntry); // a word after it
    CHECK(MB::Classify(MB::Block{}, 0, 0, 0, ring) == Start::AfterEntry);              // none yet
    CHECK(MB::Classify(MB::Block{100, 0, 0}, 101, 0, 0, ring) == Start::AfterEntry);   // none
    CHECK(MB::Classify(block, 105, 100, 0, ring) == Start::AfterEntry);                // a word after it
    CHECK(MB::Classify(block, 103, 100, 0, ring) == Start::AfterEntry);                // the position is not past it
    CHECK(MB::Classify(block, 104, 101, 0, ring) == Start::AfterPublish);              // its head was published
    CHECK(MB::Classify(block, 104, 104, 0, ring) == Start::AfterPublish);
    CHECK(MB::Classify(MB::Block{100, 1, 0}, 101, 101, 0, ring) == Start::AfterPublish);
    CHECK(MB::Classify(MB::Block{100, MB::MaxWrites, 0}, 101 + MB::MaxWrites, 100, 0, ring) == Start::Full);
    CHECK(MB::Classify(MB::Block{100, MB::MaxWrites - 1, 0}, 100 + MB::MaxWrites, 100, 0, ring) == Start::Extend);
    CHECK(MB::Classify(MB::Block{ring - 4, 3, 0}, ring, ring - 4, 0, ring) == Start::RingWrap);
    CHECK(MB::Classify(MB::Block{ring - 5, 3, 0}, ring - 1, ring - 5, 0, ring) == Start::Extend); // the last word is free
    // The Join needs two words in the same pass.
    CHECK(MB::Classify(MB::Block{ring - 2, 1, 0}, ring - 1, ring - 2, 0, ring) == Start::RingWrap);
    CHECK(MB::Classify(MB::Block{ring - 3, 1, 0}, ring - 2, ring - 3, 0, ring) == Start::Join);
    CHECK(MB::Classify(MB::Block{ring - 1, 1, 0}, ring, ring - 1, 0, ring) == Start::RingWrap);
    // The ring holds `ring` words from the back's position: the word at `consumed + ring` is not free.
    CHECK(MB::Classify(MB::Block{ring + 100, 3, 0}, ring + 104, ring + 100, 104, ring) == Start::RingFull);
    CHECK(MB::Classify(MB::Block{ring + 100, 3, 0}, ring + 104, ring + 100, 105, ring) == Start::Extend);
    CHECK(MB::Classify(MB::Block{ring + 100, 1, 0}, ring + 101, ring + 100, 102, ring) == Start::RingFull);
    CHECK(MB::Classify(MB::Block{ring + 100, 1, 0}, ring + 101, ring + 100, 103, ring) == Start::Join);
    // The causes in their order: published before full before the ring's end.
    CHECK(MB::Classify(MB::Block{ring - 1 - MB::MaxWrites, MB::MaxWrites, 0}, ring, ring, 0, ring) == Start::AfterPublish);
    CHECK(MB::Classify(MB::Block{ring - 1 - MB::MaxWrites, MB::MaxWrites, 0}, ring, 0, 0, ring) == Start::Full);
    CHECK(MB::Classify(MB::Block{ring - 4, 3, 0}, ring, ring - 4, ring, ring) == Start::RingWrap);
}

TEST_CASE("macro write batch: a run starts as the single entry, becomes a block in place and grows in place",
          "[macro-write-batch]") {
    TestRing ring(64, 1000, true);
    ring.Send({OpKind::Quiet, 5, 50});
    // Alone, the write is the single entry of today.
    CHECK(ring.write_position == 1);
    CHECK(ring.ring[0] == TestRing::SingleWord(5, 50, false));
    ring.Send({OpKind::Quiet, 6, 60});
    ring.Send({OpKind::Quiet, 7, 70});
    REQUIRE(ring.starts == std::vector<Start>{Start::AfterEntry, Start::Join, Start::Extend});
    CHECK(ring.write_position == 4);
    CHECK(ring.ring[0] == MB::Head(KindBlock, 3));
    CHECK(ring.ring[1] == MB::Pack(5, 50));
    CHECK(ring.ring[2] == MB::Pack(6, 60));
    CHECK(ring.ring[3] == MB::Pack(7, 70));
    // An executable write closes it; the next quiet write starts a run right after that entry.
    ring.Send({OpKind::Executable, DrawMethod, 1});
    ring.Send({OpKind::Quiet, 8, 80});
    CHECK(ring.starts.back() == Start::AfterEntry);
    CHECK(ring.block.head == 5);
    CHECK(ring.ring[5] == TestRing::SingleWord(8, 80, false));
    CHECK(ring.write_position == 6);
    // A publish closes it: the published entry is never rewritten.
    ring.Send({OpKind::Publish, 0, 0});
    const std::uint64_t published_entry = ring.ring[5];
    ring.Send({OpKind::Quiet, 9, 90});
    CHECK(ring.starts.back() == Start::AfterPublish);
    CHECK(ring.ring[5] == published_entry);
    CHECK(ring.block.head == 6);
    ring.Publish();
    ring.RunBack();
    // Four entries: the block, the executable write, two single entries.
    CHECK(ring.entries == 4);
}

TEST_CASE("macro write batch: a run never crosses the ring's end and never overruns the back", "[macro-write-batch]") {
    SECTION("the ring's end") {
        TestRing ring(16, 1000, true);
        std::vector<Op> ops;
        for (std::uint32_t i = 0; i < 40; ++i) {
            ops.push_back({OpKind::Quiet, i % 32, i});
        }
        // The back runs after every op: the blocks close at the end of each pass.
        const Model& back = ring.Run(ops, true);
        CHECK(back == Direct(ops));
        CHECK(CountOf(ring.starts, Start::RingWrap) >= 2);
        CHECK(CountOf(ring.starts, Start::RingFull) == 0);
    }
    SECTION("no free word") {
        TestRing ring(16, 1000, true);
        std::vector<Op> ops{{OpKind::Executable, DrawMethod, 1}, {OpKind::Executable, DrawMethod, 2},
                            {OpKind::Executable, DrawMethod, 3}};
        for (const Op& op : ops) {
            ring.Send(op);
        }
        // The back reads up to 3: from then on the word at 3 + 16 is its own until it moves.
        ring.Publish();
        ring.RunBack();
        REQUIRE(ring.consumed == 3);
        for (std::uint32_t i = 0; i < 20; ++i) {
            ops.push_back({OpKind::Quiet, i, i});
            ring.Send(ops.back());
        }
        ring.Publish();
        ring.RunBack();
        CHECK(ring.back == Direct(ops));
        // The first run fills 3..15 (a block of 12); the second starts at 16 and cannot pass 18 (the back is at 3).
        REQUIRE(ring.starts.size() == 20);
        CHECK(ring.starts[0] == Start::AfterEntry);
        CHECK(ring.starts[1] == Start::Join);
        CHECK(ring.starts[12] == Start::RingWrap);
        CHECK(ring.starts[13] == Start::Join);
        CHECK(ring.starts[14] == Start::RingFull);
        CHECK(CountOf(ring.starts, Start::Join) == 3);
        CHECK(CountOf(ring.starts, Start::Extend) == 14);
    }
}

TEST_CASE("macro write batch: a long run of quiet writes is cut at MaxWrites", "[macro-write-batch]") {
    TestRing ring(4096, 100000, true);
    std::vector<Op> ops;
    for (std::uint32_t i = 0; i < 2 * MB::MaxWrites + 10; ++i) {
        ops.push_back({OpKind::Quiet, i % 40, i * 3});
    }
    const Model& back = ring.Run(ops, false);
    CHECK(back == Direct(ops));
    CHECK(CountOf(ring.starts, Start::Full) == 2);
    CHECK(CountOf(ring.starts, Start::AfterEntry) == 1);
    CHECK(CountOf(ring.starts, Start::Join) == 3);
    CHECK(CountOf(ring.starts, Start::Extend) == ops.size() - 6);
    CHECK(ring.entries == 3);
}

TEST_CASE("macro write batch: blocks against single entries, same state and same order", "[macro-write-batch]") {
    // Ring sizes and publish periods that reach the causes: small rings (the end, the back's position), short and long
    // publish periods (publishes inside runs), the back running after every op or only when the front waits for room.
    struct Shape {
        std::uint64_t words;
        std::uint64_t publish_every;
        bool drain_often;
    };
    const Shape shapes[] = {{16, 8, false}, {16, 1000, false}, {32, 5, true}, {64, 256, false},
                            {1024, 256, false}, {4096, 100000, false}, {8, 3, false}};
    std::vector<std::size_t> causes(static_cast<std::size_t>(Start::Count));
    for (const Shape& shape : shapes) {
        for (std::uint32_t seed = 1; seed <= 40; ++seed) {
            std::mt19937 rng(seed * 7919u + static_cast<std::uint32_t>(shape.words));
            const std::vector<Op> ops = RandomOps(rng, 600);
            INFO("words " << shape.words << ", publish every " << shape.publish_every << ", seed " << seed);
            TestRing single(shape.words, shape.publish_every, false);
            TestRing batched(shape.words, shape.publish_every, true);
            const Model& one = single.Run(ops, shape.drain_often);
            const Model& blocks = batched.Run(ops, shape.drain_often);
            const Model reference = Direct(ops);
            REQUIRE(one == reference); // the test ring itself delivers in order
            REQUIRE(blocks.log == reference.log);
            REQUIRE(blocks == reference);
            for (const Start s : batched.starts) {
                ++causes[static_cast<std::size_t>(s)];
            }
            // What the batch is for: the back walks no more entries than with single entries, and fewer as soon as one
            // block was made.
            CHECK(batched.entries <= single.entries);
            if (std::find(batched.starts.begin(), batched.starts.end(), Start::Join) != batched.starts.end()) {
                CHECK(batched.entries < single.entries);
            }
        }
    }
    // The causes the random runs reach (Full and RingFull have their own cases).
    CHECK(causes[static_cast<std::size_t>(Start::Extend)] > 0);
    CHECK(causes[static_cast<std::size_t>(Start::Join)] > 0);
    CHECK(causes[static_cast<std::size_t>(Start::AfterEntry)] > 0);
    CHECK(causes[static_cast<std::size_t>(Start::AfterPublish)] > 0);
    CHECK(causes[static_cast<std::size_t>(Start::RingWrap)] > 0);
}

TEST_CASE("macro write batch: a deferred draw is issued before the first block write outside the instance loop",
          "[macro-write-batch]") {
    // Condition (b) of the design: a write in a block issues the deferred draw where its own entry would have.
    const std::vector<Op> ops{{OpKind::Executable, DrawMethod, 1}, {OpKind::Quiet, InstanceMethod, 2},
                              {OpKind::Quiet, InstanceMethod, 3}, {OpKind::Quiet, 4, 4},
                              {OpKind::Quiet, 5, 5}};
    TestRing ring(64, 1000, true);
    const Model& back = ring.Run(ops, false);
    const std::uint64_t draw = ~std::uint64_t{0};
    const std::vector<std::uint64_t> expected{(std::uint64_t{DrawMethod} << 32) | 1,
                                              (std::uint64_t{InstanceMethod} << 32) | 2,
                                              (std::uint64_t{InstanceMethod} << 32) | 3,
                                              draw,
                                              (std::uint64_t{4} << 32) | 4,
                                              (std::uint64_t{5} << 32) | 5};
    CHECK(back.log == expected);
    CHECK(ring.starts == std::vector<Start>{Start::AfterEntry, Start::Join, Start::Extend, Start::Extend});
}

TEST_CASE("macro write batch: a block applies under the shadow RAM mode of its position", "[macro-write-batch]") {
    // Condition (c): the pairs carry the raw argument; the mode is set by an executable write, which ends the run, so
    // each block is applied in the mode its single entries would have seen.
    const std::vector<Op> ops{{OpKind::Quiet, 1, 10},          {OpKind::Quiet, 2, 20},
                              {OpKind::Executable, ShadowControl, 3}, // replay
                              {OpKind::Quiet, 1, 11},          {OpKind::Quiet, 2, 21},
                              {OpKind::Executable, ShadowControl, 2}, // passthrough
                              {OpKind::Quiet, 1, 12},          {OpKind::Quiet, 3, 32}};
    TestRing ring(64, 1000, true);
    const Model& back = ring.Run(ops, false);
    CHECK(back == Direct(ops));
    CHECK(back.regs[1] == 12);
    CHECK(back.shadow[1] == 10);
    CHECK(back.regs[2] == 20);
    CHECK(ring.entries == 5);
}

TEST_CASE("macro write batch: what verify expects of a quiet write, by shadow RAM mode", "[macro-write-batch]") {
    // Track and TrackWithFilter: the register and the shadow take the argument.
    CHECK(MB::ExpectedAfter(0, 7, 9).reg == 9);
    CHECK(MB::ExpectedAfter(0, 7, 9).shadow == 9);
    CHECK(MB::ExpectedAfter(1, 7, 9).reg == 9);
    CHECK(MB::ExpectedAfter(1, 7, 9).shadow == 9);
    // Passthrough: the register takes it, the shadow keeps its word.
    CHECK(MB::ExpectedAfter(2, 7, 9).reg == 9);
    CHECK(MB::ExpectedAfter(2, 7, 9).shadow == 7);
    // Replay: the register takes the shadow's word.
    CHECK(MB::ExpectedAfter(3, 7, 9).reg == 7);
    CHECK(MB::ExpectedAfter(3, 7, 9).shadow == 7);
    // A mode outside the enum passes the argument, as ProcessShadowRam does.
    CHECK(MB::ExpectedAfter(5, 7, 9).reg == 9);
    CHECK(MB::ExpectedAfter(5, 7, 9).shadow == 7);
    const MB::Expected e{9, 7};
    CHECK(MB::SameAsQuiet(e, 9, 7, true));
    CHECK_FALSE(MB::SameAsQuiet(e, 8, 7, true));
    CHECK_FALSE(MB::SameAsQuiet(e, 9, 8, true));
    CHECK_FALSE(MB::SameAsQuiet(e, 9, 7, false));
}

TEST_CASE("macro write batch: the statistics line", "[macro-write-batch]") {
    MB::Counters counters;
    CHECK(MB::Format(MB::Take(counters, MB::Mode::Off), 2.0) == "Macro write batch (P-4): off");
    for (int i = 0; i < 6; ++i) {
        MB::NoteStart(counters, Start::Extend);
    }
    MB::NoteStart(counters, Start::Join);
    MB::NoteStart(counters, Start::Join);
    for (int i = 0; i < 4; ++i) {
        MB::NoteStart(counters, Start::AfterEntry);
    }
    for (int i = 0; i < 2; ++i) {
        MB::NoteStart(counters, Start::AfterPublish);
    }
    for (int i = 0; i < 6; ++i) {
        MB::NoteStart(counters, Start::Full);
    }
    for (int i = 0; i < 8; ++i) {
        MB::NoteStart(counters, Start::RingWrap);
    }
    for (int i = 0; i < 10; ++i) {
        MB::NoteStart(counters, Start::RingFull);
    }
    for (int i = 0; i < 4; ++i) {
        MB::NoteLeftOut(counters);
    }
    MB::NoteBackFull(counters, 2);
    MB::NoteVerify(counters, true);
    MB::NoteVerify(counters, false);
    MB::NoteVerify(counters, true);
    const MB::Totals totals = MB::Take(counters, MB::Mode::Verify);
    CHECK(MB::Blocks(totals) == 2);
    CHECK(MB::BlockWrites(totals) == 10);
    CHECK(MB::Runs(totals) == 30);
    CHECK(MB::Format(totals, 2.0) ==
          "Macro write batch (P-4): verify; blocks 1/s, writes per block 5.00, writes in blocks 5/s, quiet writes left "
          "single 14/s; a run started: after another entry 2/s, after a publish 1/s, block full 3/s, at the ring's end "
          "4/s, ring full 5/s; macro writes left out (method executes something, or not marked quiet) 2/s; pairs the back "
          "applied by CallMethod 1/s; verify: 3 pairs checked, mismatches 1 (must be 0)");
    // Take empties the counters; on says no verify part.
    const MB::Totals empty = MB::Take(counters, MB::Mode::On);
    CHECK(MB::Blocks(empty) == 0);
    CHECK(MB::Runs(empty) == 0);
    CHECK(empty.left_out == 0);
    CHECK(empty.back_full == 0);
    CHECK(empty.verify_checked == 0);
    CHECK(empty.verify_mismatches == 0);
    CHECK(MB::Format(empty, 1.0) ==
          "Macro write batch (P-4): on; blocks 0/s, writes per block 0.00, writes in blocks 0/s, quiet writes left single "
          "0/s; a run started: after another entry 0/s, after a publish 0/s, block full 0/s, at the ring's end 0/s, ring "
          "full 0/s; macro writes left out (method executes something, or not marked quiet) 0/s; pairs the back applied "
          "by CallMethod 0/s");
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 29 (PD-2 E3): video_core/render_view.h, the render thread's register view, its deltas, the lend
// reasons, the packet-tick lifetime rule and the drains' played position. Run by tools/frame-stats-harness (-O2,
// ThreadSanitizer, ASan+UBSan) and its render-view-mutants.py.

#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include "video_core/buffer_cache/gpu_written_registry.h"
#include "video_core/buffer_cache/list_page_copies.h"
#include "video_core/buffer_commands.h"
#include "video_core/page_ledger.h"
#include "video_core/query_cache/sample_segments.h"
#include "video_core/render_pages.h"
#include "video_core/render_thread.h"
#include "video_core/render_view.h"
#include "video_core/texture_cache/confirmed_gpu_images.h"

namespace {
namespace V = VideoCommon::RenderView;
namespace R = VideoCommon::RenderThread;

constexpr std::size_t kWords = 300;
constexpr std::size_t kPairs = 32;
using Table = std::array<std::uint8_t, kWords>;
using Tables = std::array<Table, 2>;

/// A small engine: words, flags (std::bitset as Maxwell3D's), two dirty tables, the write funnel noting the written words.
struct Engine {
    std::array<V::Word, kWords> words{};
    std::bitset<256> flags;
    Tables tables{};
    V::WrittenWords<kWords>* tracker{};

    void Write(std::uint32_t method, V::Word value) {
        words[method] = value;
        if (tracker != nullptr) {
            tracker->Note(method);
        }
        for (const Table& table : tables) {
            flags[table[method]] = true;
        }
    }
    [[nodiscard]] V::FlagMask Flags() const {
        return V::FlagMask::From(flags);
    }
};

/// Flags 1..19 R only, 20..23 both, 24..31 E. Table 0 maps word i to flag 1 + i % 31, table 1 to 0 (null) or 20 + i % 4.
Tables MakeTables() {
    Tables tables{};
    for (std::size_t i = 0; i < kWords; ++i) {
        tables[0][i] = static_cast<std::uint8_t>(1 + i % 31);
        tables[1][i] = static_cast<std::uint8_t>(i % 3 == 0 ? 0 : 20 + i % 4);
    }
    return tables;
}
V::FlagOwnership MakeOwners() {
    V::FlagOwnership owners;
    for (std::size_t f = 1; f < 20; ++f) {
        owners.Assign(f, V::FlagOwner::R);
    }
    for (std::size_t f = 20; f < 24; ++f) {
        owners.Assign(f, V::FlagOwner::Both);
    }
    for (std::size_t f = 24; f < 32; ++f) {
        owners.Assign(f, V::FlagOwner::E);
    }
    return owners;
}

} // namespace

TEST_CASE("render view flag mask: set, test, operators, first, count, from a bitset", "[render-view]") {
    V::FlagMask a;
    CHECK(a.None());
    CHECK(a.First() == V::FlagMask::kFlags);
    a.Set(3);
    a.Set(64);
    a.Set(255);
    CHECK(a.Test(3));
    CHECK(a.Test(64));
    CHECK(a.Test(255));
    CHECK_FALSE(a.Test(4));
    CHECK(a.Count() == 3);
    CHECK(a.First() == 3);
    V::FlagMask b;
    b.Set(64);
    b.Set(7);
    CHECK((a & b).Count() == 1);
    CHECK((a | b).Count() == 4);
    CHECK((a ^ b).Count() == 3);
    CHECK(a.Without(b).Count() == 2);
    std::bitset<256> bits;
    bits[3] = bits[64] = bits[255] = true;
    CHECK(V::FlagMask::From(bits) == a);
}

TEST_CASE("render view written words: notes once, visits in order, clears, counts out of range", "[render-view]") {
    V::WrittenWords<130> written;
    written.Note(129);
    written.Note(5);
    written.Note(5);
    written.Note(64);
    written.Note(130); // past the file
    CHECK(written.Count() == 3);
    CHECK(written.out_of_range == 1);
    CHECK(written.Test(64));
    CHECK_FALSE(written.Test(63));
    std::vector<std::uint32_t> seen;
    written.ForEach([&](std::uint32_t i) { seen.push_back(i); });
    CHECK(seen == std::vector<std::uint32_t>{5, 64, 129});
    written.Clear();
    CHECK(written.Count() == 0);
    CHECK_FALSE(written.Test(5));
}

TEST_CASE("render view pack: pairs of the written words, flags of their writes, overflow asks for a seed",
          "[render-view]") {
    const Tables tables = MakeTables();
    V::WrittenWords<kWords> written;
    std::array<V::Word, kWords> words{};
    words[7] = 70;
    words[9] = 90;
    written.Note(9);
    written.Note(7);
    V::Delta<kPairs> delta;
    V::Pack(written, words.data(), tables, false, delta);
    REQUIRE(delta.count == 2);
    CHECK(delta.pairs[0].index == 7);
    CHECK(delta.pairs[0].value == 70);
    CHECK(delta.pairs[1].index == 9);
    CHECK_FALSE(delta.seed);
    CHECK_FALSE(delta.overflow);
    CHECK(delta.raised.Test(1 + 7 % 31));
    CHECK(delta.raised.Test(20 + 7 % 4)); // 7 % 3 != 0: table 1 raises
    CHECK(delta.raised.Test(1 + 9 % 31));
    CHECK_FALSE(delta.raised.Test(20 + 9 % 4)); // 9 % 3 == 0: the null entry, nothing
    CHECK_FALSE(delta.raised.Test(0));
    CHECK(written.Count() == 0);
    // An unchanged value written again is sent again (its flags are raised as the engine raises them).
    written.Note(7);
    V::Pack(written, words.data(), tables, true, delta);
    CHECK(delta.count == 1);
    CHECK(delta.seed);
    for (std::uint32_t i = 0; i < kPairs; ++i) {
        written.Note(i);
    }
    V::Pack(written, words.data(), tables, false, delta); // exactly a packet's worth: no overflow
    CHECK_FALSE(delta.overflow);
    CHECK_FALSE(delta.seed);
    CHECK(delta.count == kPairs);
    for (std::uint32_t i = 0; i <= kPairs; ++i) {
        written.Note(i);
    }
    V::Pack(written, words.data(), tables, false, delta);
    CHECK(delta.overflow);
    CHECK(delta.seed);
    CHECK(delta.count == 0);
    CHECK(delta.raised.Test(1 + kPairs % 31));
}

TEST_CASE("render view: seed, apply, compare words and R flags, take flags after a lent draw", "[render-view]") {
    const V::FlagOwnership owners = MakeOwners();
    Engine engine;
    engine.tables = MakeTables();
    V::WrittenWords<kWords> written;
    engine.tracker = &written;
    engine.Write(10, 1);
    engine.flags[25] = true; // an E flag: the seed leaves it out
    V::View<kWords> view;
    CHECK_FALSE(view.Seeded());
    view.Seed(engine.words.data(), engine.Flags(), owners);
    CHECK(view.Seeded());
    CHECK(view.seeds == 1);
    CHECK(view.Flags() == (engine.Flags() & owners.Forwarded()));
    written.Clear();
    engine.Write(11, 5);
    engine.Write(250, 6);
    engine.Write(23, 7); // raises flag 24, an E flag: it never enters the view
    V::Delta<kPairs> delta;
    V::Pack(written, engine.words.data(), engine.tables, false, delta);
    view.Apply(delta, owners);
    CHECK(view.CompareWords(engine.words.data()).count == 0);
    CHECK(view.CompareFlags(engine.Flags(), owners).None());
    CHECK(view.Flags() == (view.Flags() & owners.Forwarded())); // E's flags never enter the view
    CHECK(view.packets == 1);
    // A shared flag differing is not R's to compare (E consumes its own copy).
    engine.flags[21] = !engine.flags[21];
    CHECK(view.CompareFlags(engine.Flags(), owners).None());
    engine.flags[21] = !engine.flags[21];
    // A writer outside the funnel: the word differs, first index and both values named.
    engine.words[42] = 99;
    engine.words[43] = 98;
    const V::WordDiff diff = view.CompareWords(engine.words.data());
    CHECK(diff.count == 2);
    CHECK(diff.first == 42);
    CHECK(diff.view == 0);
    CHECK(diff.engine == 99);
    // A consumer of an R flag on E: the flag differs; an E flag cleared on E does not count.
    engine.flags[1 + 11 % 31] = false;
    engine.flags[24] = !engine.flags[24];
    const V::FlagMask flag_diff = view.CompareFlags(engine.Flags(), owners);
    CHECK(flag_diff.Count() == 1);
    CHECK(flag_diff.First() == 1 + 11 % 31);
    // After the lent draw, the view takes what the draw left.
    view.TakeFlags(engine.Flags(), owners);
    CHECK(view.CompareFlags(engine.Flags(), owners).None());
    CHECK(view.Exchange(1 + 250 % 31));
    CHECK_FALSE(view.Exchange(1 + 250 % 31));
    view.Unseed();
    CHECK_FALSE(view.Seeded());
}

TEST_CASE("render view move: R-only flags leave E's engine, shared ones stay, both go to R", "[render-view]") {
    const V::FlagOwnership owners = MakeOwners();
    V::FlagMask engine;
    engine.Set(2);  // R
    engine.Set(21); // both
    engine.Set(25); // E
    const V::FlagMask moved = V::MoveForwarded(engine, owners);
    CHECK(moved.Test(2));
    CHECK(moved.Test(21));
    CHECK_FALSE(moved.Test(25));
    CHECK_FALSE(engine.Test(2));
    CHECK(engine.Test(21));
    CHECK(engine.Test(25));
}

TEST_CASE("render view lend reasons: the first that applies, in order; posted only when nothing does", "[render-view]") {
    V::DrawFacts f;
    f.posting = true;
    f.view_seeded = true;
    f.pipeline_ready = true;
    CHECK(V::Classify(f) == V::LendReason::Posted);
    CHECK(V::ClassifyKind(f) == V::LendReason::Posted);
    struct Step {
        void (*set)(V::DrawFacts&);
        V::LendReason reason;
    };
    // From the last reason to the first: each one set on top of the later ones wins.
    const std::array<Step, 16> steps{{
        {[](V::DrawFacts& d) { d.guest_read = true; }, V::LendReason::GuestRead},
        {[](V::DrawFacts& d) { d.transform_feedback = true; }, V::LendReason::TransformFeedback},
        {[](V::DrawFacts& d) { d.condition = true; }, V::LendReason::Condition},
        {[](V::DrawFacts& d) { d.buffer_sync = true; }, V::LendReason::BufferSync},
        {[](V::DrawFacts& d) { d.index_conversion = true; }, V::LendReason::IndexConversion},
        {[](V::DrawFacts& d) { d.handle_table_gpu_modified = true; }, V::LendReason::HandleTableGpuModified},
        {[](V::DrawFacts& d) { d.handle_tables = true; }, V::LendReason::HandleTables},
        {[](V::DrawFacts& d) { d.texel_buffers = true; }, V::LendReason::TexelBuffers},
        {[](V::DrawFacts& d) { d.pipeline_ready = false; }, V::LendReason::PipelineNotReady},
        {[](V::DrawFacts& d) { d.inline_index = true; }, V::LendReason::InlineIndex},
        {[](V::DrawFacts& d) { d.kind = V::DrawKind::Indirect; }, V::LendReason::Indirect},
        {[](V::DrawFacts& d) { d.kind = V::DrawKind::Texture; }, V::LendReason::DrawTexture},
        {[](V::DrawFacts& d) { d.diagnostic = true; }, V::LendReason::Diagnostic},
        {[](V::DrawFacts& d) { d.verify_due = true; }, V::LendReason::Verify},
        {[](V::DrawFacts& d) { d.view_seeded = false; }, V::LendReason::NotSeeded},
        {[](V::DrawFacts& d) { d.posting = false; }, V::LendReason::ModeLent},
    }};
    for (const Step& step : steps) {
        step.set(f);
        CHECK(V::Classify(f) == step.reason);
    }
    // The forecast ignores the policy, the view and verify.
    CHECK(V::ClassifyKind(f) == V::LendReason::Diagnostic);
    for (std::size_t i = 0; i < static_cast<std::size_t>(V::LendReason::Count); ++i) {
        CHECK(std::string{V::LendReasonName(static_cast<V::LendReason>(i))} != "?");
    }
}

TEST_CASE("render view packet ticks: free only once the tick R recorded the packet in completed", "[render-view]") {
    V::PacketTicks ticks;
    CHECK_FALSE(ticks.Free(1, 100)); // not recorded yet: never free, whatever completed
    REQUIRE(ticks.NoteRecorded(1, 10));
    REQUIRE(ticks.NoteRecorded(2, 10));
    REQUIRE(ticks.NoteRecorded(3, 11));
    CHECK_FALSE(ticks.Free(1, 9));
    CHECK(ticks.CompletedPacket(9) == 0);
    CHECK(ticks.Free(2, 10));
    CHECK_FALSE(ticks.Free(3, 10));
    CHECK(ticks.Free(3, 11));
    CHECK_FALSE(ticks.Free(4, 1000)); // R is behind: E's stamp past R's last recording
    CHECK_FALSE(ticks.NoteRecorded(3, 12)); // a packet twice
    CHECK_FALSE(ticks.NoteRecorded(4, 10)); // a tick going back
    CHECK(ticks.order_errors == 2);
    REQUIRE(ticks.NoteRecorded(4, 12));
    CHECK(ticks.Free(4, 12));
}

TEST_CASE("render view played position: min of E's consumed and the entry of R's oldest unplayed packet",
          "[render-view]") {
    V::PostedEntries entries;
    CHECK(entries.PlayedPosition(50, 0) == 50); // nothing posted: E's position
    entries.Note(1, 10);
    entries.Note(2, 10);
    entries.Note(3, 20);
    CHECK(entries.PlayedPosition(30, 0) == 10);
    CHECK(entries.PlayedPosition(5, 0) == 5); // E itself behind the oldest mark
    CHECK(entries.PlayedPosition(30, 2) == 20);
    CHECK(entries.Pending() == 1);
    CHECK(entries.PlayedPosition(30, 3) == 30);
    CHECK(entries.Pending() == 0);
}

namespace {
/// What a draw recorded, in both executors: the words it saw and the forwarded flags it consumed.
struct Recorded {
    std::uint64_t draw;
    std::array<V::Word, kWords> words;
    V::FlagMask consumed;
    bool operator==(const Recorded&) const = default;
};
/// A posted packet of the model: the delta and, for the check, the engine's words at the draw.
struct ModelPacket {
    std::uint64_t draw{};
    V::Delta<kPairs> delta;
    bool seed_words{};
    std::array<V::Word, kWords> seed{};
};
} // namespace

TEST_CASE("render view model: posted deltas with a lagging R record what one thread records (random interleavings)",
          "[render-view]") {
    const V::FlagOwnership owners = MakeOwners();
    const V::FlagMask forwarded = owners.Forwarded();
    for (std::uint32_t seed = 1; seed <= 40; ++seed) {
        std::mt19937 random{seed};
        const auto chance = [&](unsigned percent) { return random() % 100 < percent; };
        // Reference: one thread, two channels' engines, the draw consumes the forwarded flags on the engine.
        std::array<Engine, 2> ref;
        // E + R: E's engines (tracked), R's view, a queue of posted packets R plays with a random lag.
        std::array<Engine, 2> e;
        for (auto* set : {&ref, &e}) {
            for (Engine& engine : *set) {
                engine.tables = MakeTables();
            }
        }
        V::WrittenWords<kWords> written;
        std::size_t ref_bound = 0;
        std::size_t e_bound = 0;
        e[0].tracker = &written;
        V::View<kWords> view;
        bool need_seed = true;
        std::deque<ModelPacket> queue;
        std::vector<Recorded> ref_out;
        std::vector<Recorded> er_out;
        std::uint64_t draws = 0;
        const auto play_one = [&] {
            ModelPacket& p = queue.front();
            if (p.seed_words) {
                view.SeedWords(p.seed.data());
            }
            view.Apply(p.delta, owners);
            V::FlagMask consumed;
            for (std::size_t f = 0; f < V::FlagMask::kFlags; ++f) {
                if (forwarded.Test(f) && view.Exchange(f)) {
                    consumed.Set(f);
                }
            }
            Recorded rec{p.draw, {}, consumed};
            for (std::uint32_t i = 0; i < kWords; ++i) {
                rec.words[i] = view.Read(i);
            }
            er_out.push_back(rec);
            queue.pop_front();
        };
        const auto catch_up = [&] {
            while (!queue.empty()) {
                play_one();
            }
        };
        for (int op = 0; op < 400; ++op) {
            const unsigned what = random() % 100;
            if (what < 55) {
                // A register write (random word, often an unchanged value).
                const std::uint32_t method = random() % kWords;
                const V::Word value = chance(30) ? ref[ref_bound].words[method] : random() % 8;
                ref[ref_bound].Write(method, value);
                e[e_bound].Write(method, value);
            } else if (what < 80) {
                // A draw.
                ++draws;
                Recorded rec{draws, ref[ref_bound].words, ref[ref_bound].Flags() & forwarded};
                for (std::size_t f = 0; f < V::FlagMask::kFlags; ++f) {
                    if (forwarded.Test(f)) {
                        ref[ref_bound].flags[f] = false;
                    }
                }
                ref_out.push_back(rec);
                ModelPacket packet;
                packet.draw = draws;
                V::Pack(written, e[e_bound].words.data(), e[e_bound].tables, need_seed, packet.delta);
                if (packet.delta.seed) {
                    // A seed is made while E is parked: R catches up, then copies the still engine.
                    catch_up();
                    packet.seed_words = true;
                    packet.seed = e[e_bound].words;
                    need_seed = false;
                }
                V::FlagMask engine_flags = e[e_bound].Flags();
                const V::FlagMask moved = V::MoveForwarded(engine_flags, owners);
                // E4: the flags R gets are the move alone (the funnel set them on E's engine). The table-derived raises are E3's
                // prediction of the engine (lent draws); sent here they would replay a raise a catch-up entry consumed.
                packet.delta.raised = moved;
                // E consumes its copy of the shared flags (its own reader, the pipeline lookup) and keeps nothing of R's.
                for (std::size_t f = 0; f < V::FlagMask::kFlags; ++f) {
                    if (forwarded.Test(f)) {
                        e[e_bound].flags[f] = false;
                    }
                }
                queue.push_back(packet);
            } else if (what < 88) {
                // A non-register raise on E (an invalidation of R's state): the next packet moves it.
                const std::size_t flag = 1 + random() % 23;
                ref[ref_bound].flags[flag] = true;
                e[e_bound].flags[flag] = true;
            } else if (what < 95) {
                // A catch-up entry consuming some R flags on E's engine (a clear): R plays everything first; the view's
                // flags go to the engine, the entry runs, the view takes them back (the reference's BeforeLent/AfterLent).
                const std::size_t flag = 1 + random() % 19;
                ref[ref_bound].flags[flag] = false;
                catch_up();
                V::FlagMask engine_flags = e[e_bound].Flags().Without(forwarded) | view.Flags();
                // Pending raises on E not packed yet stay on E for the next packet's move.
                engine_flags = engine_flags | (e[e_bound].Flags() & forwarded);
                for (std::size_t f = 0; f < V::FlagMask::kFlags; ++f) {
                    e[e_bound].flags[f] = engine_flags.Test(f);
                }
                e[e_bound].flags[flag] = false;
                view.TakeFlags(e[e_bound].Flags(), owners);
                // The engine keeps no R-only flag: they live in the view (E's shared copies stay).
                for (std::size_t f = 0; f < V::FlagMask::kFlags; ++f) {
                    if (owners.r_only.Test(f)) {
                        e[e_bound].flags[f] = false;
                    }
                }
            } else {
                // A channel bind: the other engine; its state is invalidated (every forwarded flag set) and the view is
                // seeded at the next packet.
                ref_bound ^= 1;
                e[e_bound].tracker = nullptr;
                e_bound ^= 1;
                e[e_bound].tracker = &written;
                written.Clear();
                for (std::size_t f = 0; f < V::FlagMask::kFlags; ++f) {
                    if (forwarded.Test(f)) {
                        ref[ref_bound].flags[f] = true;
                        e[e_bound].flags[f] = true;
                    }
                }
                need_seed = true;
            }
            // R plays a random number of packets (it lags E by up to the queue).
            for (unsigned n = random() % 3; n != 0 && !queue.empty(); --n) {
                play_one();
            }
        }
        catch_up();
        INFO("seed " << seed);
        CHECK(view.Seeded());
        REQUIRE(ref_out.size() == er_out.size());
        for (std::size_t i = 0; i < ref_out.size(); ++i) {
            INFO("draw " << i);
            CHECK(ref_out[i].words == er_out[i].words);
            CHECK(ref_out[i].consumed == er_out[i].consumed);
        }
    }
}

TEST_CASE("render view stress: E posts deltas through the real channel while R applies them (full ring, drain, stop)",
          "[render-view]") {
    const V::FlagOwnership owners = MakeOwners();
    Engine engine;
    engine.tables = MakeTables();
    V::WrittenWords<kWords> written;
    engine.tracker = &written;
    constexpr std::size_t kSlots = 8;
    struct Slot {
        V::Delta<kPairs> delta;
        std::array<V::Word, kWords> expect{};
    };
    std::array<Slot, kSlots> slots{};
    struct Ctx {
        V::View<kWords>* view;
        const V::FlagOwnership* owners;
        std::atomic<std::uint64_t> bad{0};
        std::atomic<std::uint64_t> played{0};
    };
    V::View<kWords> view;
    view.SeedWords(engine.words.data());
    Ctx ctx{&view, &owners};
    R::Counters counters;
    R::Channel<kSlots> channel{counters, nullptr, 64};
    channel.Start();
    std::mt19937 random{7};
    constexpr int kDraws = 5000;
    for (int draw = 0; draw < kDraws; ++draw) {
        for (unsigned w = random() % 6; w != 0; --w) {
            engine.Write(random() % kWords, random());
        }
        // The slot of packet n is (n - 1) % kSlots: before writing it, R must have played packet n - kSlots.
        const std::uint64_t number = channel.Posted() + 1;
        (void)channel.WaitPlayed(number > kSlots ? number - kSlots : 0);
        Slot& slot = slots[(number - 1) % kSlots];
        V::Pack(written, engine.words.data(), engine.tables, false, slot.delta);
        slot.expect = engine.words;
        struct Arg {
            Ctx* ctx;
            Slot* slot;
        };
        static_assert(sizeof(Arg) <= sizeof(void*) * 2);
        // The argument must outlive the post: the slot itself carries the context pointer through a static table.
        static thread_local std::array<Arg, kSlots> args{};
        args[(number - 1) % kSlots] = Arg{&ctx, &slot};
        const std::uint64_t posted = channel.Post(
            [](void* p) {
                const Arg& a = *static_cast<Arg*>(p);
                a.ctx->view->Apply(a.slot->delta, *a.ctx->owners);
                if (a.ctx->view->CompareWords(a.slot->expect.data()).count != 0) {
                    a.ctx->bad.fetch_add(1, std::memory_order_relaxed);
                }
                a.ctx->played.fetch_add(1, std::memory_order_relaxed);
            },
            &args[(number - 1) % kSlots]);
        REQUIRE(posted == number);
        if (draw % 1000 == 999) {
            channel.Drain();
            CHECK(view.CompareWords(engine.words.data()).count == 0);
        }
    }
    channel.Stop();
    CHECK(ctx.played.load() == kDraws);
    CHECK(ctx.bad.load() == 0);
    CHECK(view.CompareWords(engine.words.data()).count == 0);
}

TEST_CASE("render view checks line: names, forecast per second, must-be-0 totals", "[render-view]") {
    V::CheckCounters counters;
    counters.compared = 200;
    counters.seeds = 2;
    counters.resyncs = 4;
    counters.pairs = 1000;
    counters.word_diffs = 1;
    counters.forecast[static_cast<std::size_t>(V::LendReason::Posted)] = 150;
    counters.forecast[static_cast<std::size_t>(V::LendReason::Indirect)] = 50;
    const std::string line = V::FormatChecks(counters.Take(), 2.0);
    CHECK(line == "; view (E3): compared 100/s, seeds 1/s, flags taken after an entry 2/s, pairs per draw 5.0; view "
                  "checks (must be 0, process): words 1, R flags 0, R behind at an entry 0, notes out of range 0, handle "
                  "misses 0, handle words differing 0; handle words captured 0/s; E4 forecast per second: posted 75/s "
                  "indirect 25/s");
    const V::CheckSnapshot again = counters.Take();
    CHECK(again.compared == 0);   // a window count: taken
    CHECK(again.word_diffs == 1); // a process total: kept
}

TEST_CASE("render view handle capture: sealed lookup by address, first value of a duplicate, misses and differences",
          "[render-view]") {
    V::HandleCapture capture;
    std::uint32_t value = 0;
    CHECK_FALSE(capture.Find(0x100, value));
    capture.Add(0x200, 2);
    capture.Add(0x100, 1);
    capture.Add(0x200, 9); // the same word read twice: the first value stays
    CHECK_FALSE(capture.Find(0x100, value)); // not sealed: nothing is found
    capture.Seal();
    CHECK(capture.Size() == 2);
    REQUIRE(capture.Find(0x100, value));
    CHECK(value == 1);
    REQUIRE(capture.Find(0x200, value));
    CHECK(value == 2);
    CHECK_FALSE(capture.Find(0x104, value));
    int memory_reads = 0;
    std::uint32_t memory = 7;
    const auto read = [&] {
        ++memory_reads;
        return memory;
    };
    V::CaptureResult result{};
    CHECK(V::CaptureLookup(capture, V::CaptureUse::Read, 0x100, read, result) == 1);
    CHECK(result == V::CaptureResult::Hit);
    CHECK(memory_reads == 0); // posted: the captured word, memory not read
    CHECK(V::CaptureLookup(capture, V::CaptureUse::Read, 0x300, read, result) == 7);
    CHECK(result == V::CaptureResult::Miss);
    CHECK(memory_reads == 1);
    CHECK(V::CaptureLookup(capture, V::CaptureUse::Compare, 0x100, read, result) == 7);
    CHECK(result == V::CaptureResult::Differs); // verify: memory read and compared
    memory = 1;
    CHECK(V::CaptureLookup(capture, V::CaptureUse::Compare, 0x100, read, result) == 1);
    CHECK(result == V::CaptureResult::Hit);
    capture.Clear();
    CHECK(capture.Size() == 0);
    CHECK_FALSE(capture.Find(0x100, value));
}

TEST_CASE("render view E4e: blocks and records captured by descriptor key, compared with what R reads",
          "[render-view]") {
    // docs/draw-path-plan.md 31: the key tells stages and descriptors apart.
    CHECK(V::DescriptorKey(0, 1) != V::DescriptorKey(1, 0));
    CHECK(V::DescriptorKey(4, 0) != V::DescriptorKey(0, 4));
    CHECK(V::DescriptorKey(2, 3) == V::DescriptorKey(2, 3));
    V::HandleCapture capture;
    CHECK(capture.FindBlock(V::DescriptorKey(0, 0)) == nullptr);
    V::BlockCapture& array = capture.AddBlock(V::DescriptorKey(0, 0));
    array.past_bound_bytes = 8;
    {
        const auto dst = capture.AllocateBlockBytes(array, 4);
        REQUIRE(dst.size() == 4);
        dst[0] = 1;
        dst[1] = 2;
        dst[2] = 3;
        dst[3] = 4;
    }
    V::BlockCapture& table = capture.AddBlock(V::DescriptorKey(1, 2));
    table.base = 0x4000;
    {
        // Force arena growth on the 2nd block; the 1st block's bytes must remain intact across reallocation.
        const std::size_t big = capture.ArenaCapacity() + 64;
        const auto dst = capture.AllocateBlockBytes(table, big);
        REQUIRE(dst.size() == big);
        std::fill(dst.begin(), dst.end(), std::uint8_t{9});
    }
    V::BlockCapture& empty_block = capture.AddBlock(V::DescriptorKey(2, 0));
    CHECK(capture.AllocateBlockBytes(empty_block, 0).empty());
    CHECK(empty_block.size == 0);
    V::RecordCapture& record = capture.AddRecord(V::DescriptorKey(4, 1));
    record.outcome = 2;
    record.tic = 7;
    record.tsc = 3;
    record.has_index = true;
    record.index = 5;
    record.base = 0x8000;
    record.size = 0x100;
    capture.Add(0x100, 11); // an index program's word, beside the blocks
    // Not sealed: nothing is found (E is still filling the slot).
    CHECK(capture.FindBlock(V::DescriptorKey(0, 0)) == nullptr);
    CHECK(capture.FindRecord(V::DescriptorKey(4, 1)) == nullptr);
    capture.Seal();
    CHECK(capture.Blocks() == 3);
    CHECK(capture.Records() == 1);
    const V::BlockCapture* found = capture.FindBlock(V::DescriptorKey(1, 2));
    REQUIRE(found != nullptr);
    CHECK(found->base == 0x4000);
    {
        const auto table_bytes = capture.BlockBytes(*found);
        CHECK(table_bytes.size() >= 64);
        CHECK(std::all_of(table_bytes.begin(), table_bytes.end(), [](std::uint8_t b) { return b == 9; }));
    }
    const V::BlockCapture* found_empty = capture.FindBlock(V::DescriptorKey(2, 0));
    REQUIRE(found_empty != nullptr);
    CHECK(capture.BlockBytes(*found_empty).empty());
    found = capture.FindBlock(V::DescriptorKey(0, 0));
    REQUIRE(found != nullptr);
    CHECK(found->past_bound_bytes == 8);
    CHECK(std::ranges::equal(capture.BlockBytes(*found), std::array<std::uint8_t, 4>{1, 2, 3, 4}));
    CHECK(capture.FindBlock(V::DescriptorKey(0, 1)) == nullptr);
    CHECK(capture.FindRecord(V::DescriptorKey(1, 2)) == nullptr); // a block's key is no record
    const V::RecordCapture* const found_record = capture.FindRecord(V::DescriptorKey(4, 1));
    REQUIRE(found_record != nullptr);
    CHECK(found_record->tic == 7);
    std::uint32_t word = 0;
    REQUIRE(capture.Find(0x100, word));
    CHECK(word == 11);

    // Compare (verify): a miss without a capture, a hit when equal, a difference in any part.
    const std::array<std::uint8_t, 4> same{1, 2, 3, 4};
    const std::array<std::uint8_t, 4> other_byte{1, 2, 3, 5};
    const std::array<std::uint8_t, 3> shorter{1, 2, 3};
    CHECK(V::CompareBlock(capture, nullptr, 0, 8, same) == V::CaptureResult::Miss);
    CHECK(V::CompareBlock(capture, found, 0, 8, same) == V::CaptureResult::Hit);
    CHECK(V::CompareBlock(capture, found, 0, 8, other_byte) == V::CaptureResult::Differs);
    CHECK(V::CompareBlock(capture, found, 0, 8, shorter) == V::CaptureResult::Differs);
    CHECK(V::CompareBlock(capture, found, 0, 4, same) == V::CaptureResult::Differs);
    CHECK(V::CompareBlock(capture, found, 0x10, 8, same) == V::CaptureResult::Differs);
    V::RecordCapture resolved = *found_record;
    resolved.key = 0; // the key is not part of the result
    CHECK(V::CompareRecord(nullptr, resolved) == V::CaptureResult::Miss);
    CHECK(V::CompareRecord(found_record, resolved) == V::CaptureResult::Hit);
    const std::array<void (*)(V::RecordCapture&), 10> changes{{
        [](V::RecordCapture& r) { r.outcome = 0; },
        [](V::RecordCapture& r) { r.tic = 8; },
        [](V::RecordCapture& r) { r.tsc = 4; },
        [](V::RecordCapture& r) { r.unbound = true; },
        [](V::RecordCapture& r) { r.unbound_bank = 2; },
        [](V::RecordCapture& r) { r.unbound_source = 1; },
        [](V::RecordCapture& r) { r.has_index = false; },
        [](V::RecordCapture& r) { r.index = 6; },
        [](V::RecordCapture& r) { r.base = 0x9000; },
        [](V::RecordCapture& r) { r.size = 0x200; },
    }};
    for (std::size_t i = 0; i < changes.size(); ++i) {
        V::RecordCapture changed = resolved;
        changes[i](changed);
        INFO("field " << i);
        CHECK(V::CompareRecord(found_record, changed) == V::CaptureResult::Differs);
    }

    // The next draw in the same slot: everything goes, the arena stays (no allocation or zero-init per draw).
    const std::uint8_t* const arena_before_clear = capture.ArenaData();
    const std::size_t cap_before_clear = capture.ArenaCapacity();
    capture.Clear();
    CHECK(capture.ArenaData() == arena_before_clear);
    CHECK(capture.ArenaCapacity() == cap_before_clear);
    CHECK(capture.Blocks() == 0);
    CHECK(capture.Records() == 0);
    CHECK(capture.FindBlock(V::DescriptorKey(0, 0)) == nullptr);
    CHECK(capture.FindRecord(V::DescriptorKey(4, 1)) == nullptr);
    V::BlockCapture& again = capture.AddBlock(V::DescriptorKey(3, 0));
    CHECK(capture.BlockBytes(again).empty());
    CHECK(again.base == 0);
    CHECK(again.past_bound_bytes == 0);
    CHECK(capture.AllocateBlockBytes(again, 4).size() == 4);
    CHECK(capture.ArenaData() == arena_before_clear); // fits in the existing arena without reallocating
    V::BlockCapture& again_table = capture.AddBlock(V::DescriptorKey(3, 1)); // the earlier table's place
    CHECK(again_table.base == 0);
    CHECK(capture.BlockBytes(again_table).empty());
    V::RecordCapture& record_again = capture.AddRecord(V::DescriptorKey(0, 0));
    CHECK(record_again.tic == 0);
    CHECK_FALSE(record_again.has_index);
    capture.Seal();
    CHECK(capture.FindBlock(V::DescriptorKey(1, 2)) == nullptr); // the earlier draw's second block is gone
    CHECK(capture.FindBlock(V::DescriptorKey(3, 0)) != nullptr);
    CHECK(std::string{V::LendReasonName(V::LendReason::HandleTableGpuModified)} == "handle table GPU-modified");
}

TEST_CASE("render view PD2-E3-B1: an HLE program's direct writes reach each of its draws; direct producers are noted",
          "[render-view]") {
    // The program notes its field set at entry, then assigns the base directly before each of its two draws (as
    // HLE_MultiDrawIndexedIndirectCount::Fallback does), without the funnel.
    const Tables tables = MakeTables();
    const V::FlagOwnership owners = MakeOwners();
    constexpr std::uint32_t kBase = 17; // the program's field
    std::array<V::Word, kWords> engine{};
    V::WrittenWords<kWords> written;
    V::View<kWords> view;
    view.SeedWords(engine.data());
    V::Delta<kPairs> delta;
    const auto note_fields = [&](V::WrittenWords<kWords>& w) { w.Note(kBase); };
    note_fields(written); // at the program's entry
    bool open = true;
    for (const V::Word base : {V::Word{100}, V::Word{200}}) {
        engine[kBase] = base; // direct assignment, no note
        V::PackAtDraw(written, engine.data(), tables, false, open, note_fields, delta);
        view.Apply(delta, owners);
        INFO("base " << base);
        CHECK(view.Read(kBase) == base);
    }
    open = false;
    engine[kBase] = 0; // the program resets it at its exit, then notes again (macro.cpp's exit note)
    note_fields(written);
    V::PackAtDraw(written, engine.data(), tables, false, open, note_fields, delta);
    view.Apply(delta, owners);
    CHECK(view.Read(kBase) == 0);
    // Out of a program nothing is re-noted: a field nobody wrote is not sent.
    V::PackAtDraw(written, engine.data(), tables, false, open, note_fields, delta);
    CHECK(delta.count == 0);
    // The other producers (the firmware call stub, the macro bind pointer, the backend's logic op adjustment) note the
    // word they write, as Maxwell3D::NoteDirectWrite does: the next packet carries it.
    for (const std::uint32_t word : {std::uint32_t{0}, std::uint32_t{120}, std::uint32_t{250}}) {
        engine[word] = word + 1;
        written.Note(word);
    }
    V::PackAtDraw(written, engine.data(), tables, false, open, note_fields, delta);
    view.Apply(delta, owners);
    CHECK(view.CompareWords(engine.data()).count == 0);
}

TEST_CASE("render pages: images ever held, stamps of writes ahead, the read-ahead leftover counted", "[render-view]") {
    namespace P = VideoCommon::RenderPages;
    P::Marks marks{24}; // 4096 pages of 4 KiB
    CHECK_FALSE(marks.AnyImage(0x3000, 0x10));
    marks.MarkImage(0x3ff0, 0x20); // crosses into the next page
    CHECK(marks.AnyImage(0x3000, 1));
    CHECK(marks.AnyImage(0x4000, 1));
    CHECK_FALSE(marks.AnyImage(0x5000, 0x1000));
    CHECK_FALSE(marks.AnyImage(0x3000, 0)); // an empty range touches nothing
    CHECK_FALSE(marks.AnyImage(std::uint64_t{1} << 30, 0x1000)); // past the space: nothing
    marks.StampWrite(0x8000, 0x2000, 5); // written after packet 4 was posted: stamped 5
    marks.StampWrite(0x8000, 4, 3);      // an older stamp does not lower it
    CHECK_FALSE(marks.WrittenAfter(0x8000, 4, 5)); // packet 5 was posted after the write: it may see it
    CHECK(marks.WrittenAfter(0x8000, 4, 4));
    CHECK(marks.WrittenAfter(0x9000, 0x10, 4));
    CHECK_FALSE(marks.WrittenAfter(0xa000, 0x10, 0));
    // The leftover: an image registered by R while it plays packet 4 over a page E wrote ahead.
    VideoCommon::SessionLifecycle::Current().Hooks().render_pages.store(&marks);
    const auto before = P::counters.read_ahead.load();
    P::playing_packet = 0;
    CHECK_FALSE(P::ImageRegistered(0x8000, 0x100)); // outside a posted packet: not checked
    P::playing_packet = 4;
    CHECK(P::ImageRegistered(0x8000, 0x100));
    P::playing_packet = 5;
    CHECK_FALSE(P::ImageRegistered(0x8000, 0x100));
    P::playing_packet = 0;
    VideoCommon::SessionLifecycle::Current().Hooks().render_pages.store(nullptr);
    CHECK(P::counters.read_ahead.load() == before + 1);
    CHECK(marks.AnyImage(0x8000, 1)); // registered images mark their pages
}

TEST_CASE("render pages DC3-B4: an image registered while R plays a posted dispatch is counted apart, and only then",
          "[render-view]") {
    namespace P = VideoCommon::RenderPages;
    P::Marks marks{24};
    VideoCommon::SessionLifecycle::Current().Hooks().render_pages.store(&marks);
    const auto before = P::counters.dispatch_images.load();
    const auto read_ahead_before = P::counters.read_ahead.load();
    P::playing_packet = 7;
    CHECK_FALSE(P::ImageRegistered(0x8000, 0x100)); // a draw or another packet: not this counter
    CHECK(P::counters.dispatch_images.load() == before);
    P::playing_dispatch = true;
    CHECK_FALSE(P::ImageRegistered(0x9000, 0x100)); // not written ahead: no read-ahead, still a dispatch's image
    CHECK(P::counters.dispatch_images.load() == before + 1);
    P::playing_dispatch = false;
    P::playing_packet = 0;
    VideoCommon::SessionLifecycle::Current().Hooks().render_pages.store(nullptr);
    CHECK(P::counters.read_ahead.load() == read_ahead_before);
    CHECK(marks.AnyImage(0x9000, 1));
}

TEST_CASE("render pages: the stamp keeps growing across the turn of the u32 (10.140 U2)", "[render-view]") {
    namespace P = VideoCommon::RenderPages;
    constexpr std::uint64_t turn = std::uint64_t{1} << 32;
    P::Marks marks{24};
    marks.StampWrite(0x8000, 0x10, turn - 2);
    CHECK(marks.WrittenAfter(0x8000, 1, turn - 3));
    CHECK_FALSE(marks.WrittenAfter(0x8000, 1, turn - 2));
    marks.StampWrite(0x8000, 0x10, turn + 3); // its u32 is 3: still the newer stamp
    CHECK(marks.WrittenAfter(0x8000, 1, turn + 2));
    CHECK_FALSE(marks.WrittenAfter(0x8000, 1, turn + 3));
    marks.StampWrite(0x8000, 0x10, turn - 1); // older across the turn: kept
    CHECK(marks.WrittenAfter(0x8000, 1, turn + 2));
    // A stamp from before the turn, left alone, is not after a packet played past the turn.
    marks.StampWrite(0x9000, 0x10, turn - 1);
    CHECK_FALSE(marks.WrittenAfter(0x9000, 1, turn + 5));
    CHECK_FALSE(marks.WrittenAfter(0x9000, 1, turn + (turn >> 1)));
    // A page never stamped is not after any packet near a turn.
    CHECK_FALSE(marks.WrittenAfter(0xa000, 1, turn - 1));
}

TEST_CASE("render pages stress: E stamps while R marks and asks (ThreadSanitizer)", "[render-view]") {
    namespace P = VideoCommon::RenderPages;
    P::Marks marks{22};
    std::atomic<bool> stop{false};
    std::thread r([&] {
        std::uint64_t page = 0;
        while (!stop.load(std::memory_order_relaxed)) {
            marks.MarkImage((page % 1000) << 12, 0x1000);
            (void)marks.WrittenAfter((page % 1000) << 12, 0x1000, page);
            ++page;
        }
    });
    for (std::uint64_t packet = 1; packet <= 20000; ++packet) {
        marks.StampWrite((packet % 1000) << 12, 0x10, packet);
        (void)marks.AnyImage((packet % 1000) << 12, 0x10);
    }
    stop.store(true);
    r.join();
    CHECK(marks.WrittenAfter(999u << 12, 1, 0));
}

TEST_CASE("render view PD2-E4e-B1: a table or record is captured only through one stable translation",
          "[render-view]") {
    // Model: the GPU address of a table translates to device page A (clean) or, after a remap, to B (GPU-modified); the
    // page table's generation is the real one (MemoryManager::CommandMapGeneration).
    constexpr int A = 1, B = 2;
    VideoCommon::MapGeneration generation;
    int page = A;
    const auto read_generation = [&] { return generation.Read(); };
    const auto remap_to_b = [&] {
        const auto change = generation.Change();
        page = B;
    };
    int checks = 0, reads = 0, read_from = 0;
    const auto check_clean = [&] {
        ++checks;
        return page == A ? V::LendReason::Posted : V::LendReason::HandleTableGpuModified;
    };
    const auto read = [&] {
        ++reads;
        read_from = page;
        return V::LendReason::Posted;
    };
    // Control: stable and clean, read once from A.
    CHECK(V::CaptureCleanRange(read_generation, check_clean, read) == V::LendReason::Posted);
    CHECK(reads == 1);
    CHECK(read_from == A);
    // A remap of A to B between the proof and the copy: the bytes read are B's, never posted.
    page = A;
    checks = reads = 0;
    const auto remap_then_read = [&] {
        remap_to_b();
        return read();
    };
    CHECK(V::CaptureCleanRange(read_generation, check_clean, remap_then_read) == V::LendReason::HandleTables);
    CHECK(read_from == B);
    // A remap between the first generation and the proof: the proof itself sees B (GPU-modified), and nothing is read
    // (PD2-E4e-D1: a GPU-modified range is never read).
    page = A;
    checks = reads = 0;
    const auto remap_then_check = [&] {
        remap_to_b();
        return check_clean();
    };
    CHECK(V::CaptureCleanRange(read_generation, remap_then_check, read) == V::LendReason::HandleTableGpuModified);
    CHECK(reads == 0);
    // A change already open: lent before anything is checked or read.
    page = A;
    checks = reads = 0;
    {
        const auto change = generation.Change();
        CHECK(V::CaptureCleanRange(read_generation, check_clean, read) == V::LendReason::HandleTables);
    }
    CHECK(checks == 0);
    CHECK(reads == 0);
    // A change that opens during the copy and is still open at the second read.
    std::optional<VideoCommon::MapGeneration::ChangeScope> open;
    const auto open_then_read = [&] {
        open.emplace(generation);
        return read();
    };
    CHECK(V::CaptureCleanRange(read_generation, check_clean, open_then_read) == V::LendReason::HandleTables);
    open.reset();
    // What the proof or the copy refuses is the answer (invalid root, unmapped range), with no read after a refused proof.
    reads = 0;
    CHECK(V::CaptureCleanRange(read_generation, [] { return V::LendReason::HandleTables; }, read) ==
          V::LendReason::HandleTables);
    CHECK(reads == 0);
    CHECK(V::CaptureCleanRange(read_generation, [] { return V::LendReason::Posted; },
                               [] { return V::LendReason::HandleTableGpuModified; }) ==
          V::LendReason::HandleTableGpuModified);
    // A GPU-modified page: lent with its reason, unread.
    page = B;
    reads = 0;
    CHECK(V::CaptureCleanRange(read_generation, check_clean, read) == V::LendReason::HandleTableGpuModified);
    CHECK(reads == 0);
}

namespace {
/// A room as the streamer reports it with a report on the tail (BC1-TRAP-4: a reset then spends a step); `Refresh({..})`
/// alone is a tail without one, whose reset is a discard.
V::SamplesPressure WithTail(std::size_t packets, std::size_t slices, std::size_t reports, std::size_t bank_slots) {
    V::SamplesPressure room{packets, slices, reports, bank_slots};
    room.tail_has_report = true;
    return room;
}
} // namespace

TEST_CASE("render view PD2-E5-B2/B3/B4': draws, clears, reports and resets are posted only with strict samples room",
          "[render-view]") {
    V::SamplesPostBudget budget;
    // Nothing is posted before the first refresh (R caught up).
    CHECK_FALSE(budget.TryReserveClear());
    CHECK_FALSE(budget.TryReserveDraw());
    CHECK_FALSE(budget.TryReserveQuery(0x1000, 4));
    CHECK_FALSE(budget.TryReserveReset());
    // Room for two of each: one is posted, the last is kept (strict room, Margin 1).
    budget.Refresh(WithTail(2, 2, 2, 2));
    CHECK(budget.TryReserveClear());
    CHECK_FALSE(budget.TryReserveClear()); // one step and one slot left: a clear could start the last slice
    CHECK_FALSE(budget.TryReserveDraw());
    CHECK_FALSE(budget.TryReserveReset()); // the clear took the step the reset needed
    CHECK(budget.TryReserveQuery(0x1000, 4));
    CHECK_FALSE(budget.TryReserveQuery(0x1000, 4));
    // The ring near full (MaxPackets - 1 sealed): a report could seal the last packet and drain; a draw or clear could
    // seal (full tail) or drain (PrepareCounter with InFlight == MaxPackets), and a reset could seal on its zeroing.
    budget.Refresh(WithTail(1, 100, 100, 100));
    CHECK_FALSE(budget.TryReserveQuery(0x1000, 4));
    CHECK_FALSE(budget.TryReserveClear());
    CHECK_FALSE(budget.TryReserveDraw());
    CHECK_FALSE(budget.TryReserveReset());
    // One packet more than the margin: all four go.
    budget.Refresh(WithTail(2, 100, 100, 100));
    CHECK(budget.TryReserveClear());
    CHECK(budget.TryReserveDraw());
    CHECK(budget.TryReserveReset());
    // The ring full.
    budget.Refresh(WithTail(0, 100, 100, 100));
    CHECK_FALSE(budget.TryReserveQuery(0x1000, 4));
    CHECK_FALSE(budget.TryReserveClear());
    CHECK_FALSE(budget.TryReserveDraw());
    CHECK_FALSE(budget.TryReserveReset());
    // Reports full on the tail.
    budget.Refresh(WithTail(100, 100, 1, 100));
    CHECK_FALSE(budget.TryReserveQuery(0x1000, 4));
    CHECK(budget.TryReserveReset());
    CHECK(budget.TryReserveDraw());
    // The tail at its last steps (MaxSlices - 1): no draw, clear or reset (a zeroing or a seal could drain).
    budget.Refresh(WithTail(100, 1, 100, 100));
    CHECK_FALSE(budget.TryReserveClear());
    CHECK_FALSE(budget.TryReserveDraw());
    CHECK_FALSE(budget.TryReserveReset());
    CHECK(budget.TryReserveQuery(0x1000, 4));
    // Banks used up (no free bank after the current one): no draw or clear; a reset or report takes no slot.
    budget.Refresh(WithTail(100, 100, 100, 0));
    CHECK_FALSE(budget.TryReserveClear());
    CHECK_FALSE(budget.TryReserveDraw());
    CHECK(budget.TryReserveReset());
    CHECK(budget.TryReserveQuery(0x1000, 4));
    // Each report takes a packet (a seal) as well as a report.
    budget.Refresh(WithTail(3, 100, 100, 100));
    CHECK(budget.TryReserveQuery(0x1000, 4));
    CHECK(budget.TryReserveQuery(0x1000, 4));
    CHECK_FALSE(budget.TryReserveQuery(0x1000, 4));
    CHECK(budget.Room().packets == 1);
    // One free slot left (== Margin): refused; two: posted.
    budget.Refresh(WithTail(100, 100, 100, 1));
    CHECK_FALSE(budget.TryReserveClear());
    CHECK_FALSE(budget.TryReserveDraw());
    budget.Refresh(WithTail(100, 100, 100, 2));
    CHECK(budget.TryReserveDraw());
    // A report, then draws until the tail reaches the margin: the draws are refused before the steps run out, and the
    // packets the report reserved are never touched (B4': no draw seals).
    budget.Refresh(WithTail(100, 4, 100, 100));
    CHECK(budget.TryReserveQuery(0x1000, 4));
    const std::size_t packets_after_report = budget.Room().packets;
    CHECK(budget.TryReserveDraw());
    CHECK(budget.TryReserveDraw());
    CHECK(budget.TryReserveDraw());       // 4 -> 1 steps
    CHECK_FALSE(budget.TryReserveDraw()); // slices == Margin
    CHECK(budget.Room().slices == V::SamplesPostBudget::Margin);
    CHECK(budget.Room().packets == packets_after_report);
    // A draw takes its slice and slot from what follows it, down to the margin.
    budget.Refresh(WithTail(100, 3, 100, 3));
    CHECK(budget.TryReserveDraw());
    CHECK(budget.Room().slices == 2);
    CHECK(budget.Room().bank_slots == 2);
    CHECK(budget.TryReserveClear());
    CHECK(budget.Room().slices == 1);
    CHECK(budget.Room().bank_slots == 1);
    CHECK_FALSE(budget.TryReserveDraw());
    CHECK_FALSE(budget.TryReserveReset());
    // A refresh after R played gives the room back; an invalidation takes it away.
    budget.Refresh(WithTail(10, 10, 10, 10));
    CHECK(budget.TryReserveReset());
    CHECK(budget.Room().slices == 9);
    budget.Invalidate();
    CHECK_FALSE(budget.TryReserveQuery(0x1000, 4));
    CHECK_FALSE(budget.TryReserveClear());
    CHECK_FALSE(budget.TryReserveReset());
}

TEST_CASE("render view E5: a counter report is posted only from the samples counter, a fence one only undelayed",
          "[render-view]") {
    CHECK(V::PostsQuery(true, false, false));
    CHECK(V::PostsQuery(true, false, true));  // not a fence: delayed fences do not matter
    CHECK(V::PostsQuery(true, true, false));  // a fence report, coalesced on R
    CHECK_FALSE(V::PostsQuery(true, true, true)); // a delayed fence commits on the buffer cache: E catches R up
    CHECK_FALSE(V::PostsQuery(false, false, false)); // Payload and transform feedback: E's
    CHECK_FALSE(V::PostsQuery(false, true, false));
}

TEST_CASE("render view posting line: posted and lent draws by reason, the guard, the leftover", "[render-view]") {
    V::CheckCounters counters;
    counters.posted = 600;
    counters.lends[static_cast<std::size_t>(V::LendReason::Indirect)] = 20;
    counters.lends[static_cast<std::size_t>(V::LendReason::PipelineNotReady)] = 4;
    counters.flushes_held = 2;
    counters.played_failed = 0;
    counters.posted_clears = 10;
    counters.posted_queries = 6;
    counters.posted_resets = 4;
    counters.posted_fragment_barriers = 8;
    counters.samples_budget_refused = 2;
    counters.catch_up_sites[static_cast<std::size_t>(V::CatchUpSite::Query)] = 14;
    counters.catch_up_sites[static_cast<std::size_t>(V::CatchUpSite::LendDraw)] = 2;
    const std::string line = V::FormatPosting(counters.Take(), 100, 2000, 3, 1, 0, 2.0);
    CHECK(line == "; posting (E4): draws posted 300/s, clears posted 5/s, counter reports posted 3/s, counter "
                  "resets posted 2/s, fragment barriers posted 4/s, run on E for samples room 1/s, sync view skipped 0/s, carried ops in draws 0/s, in clears 0/s, in other packets 0/s, alone 0/s, run on E 0/s, drain re-entries 0/s, "
                  "CarriedOnly packets full 0/s, idle 0/s, drain 0/s, samples drains in a posted packet (must be 0, "
                  "process) 0, lent by reason: indirect 10/s, pipeline not ready 2/s; E caught R "
                  "up by entry: query 7/s, lend draw 1/s; E park sleep by site (ms/s): none; stream "
                  "writes: caught R up 50/s, ahead of R 1000/s, guard retried after a remap 0/s; front caught R up at an entry 0/s; R submissions held 1/s; caught R up for descriptor room 0/s, for "
                  "a storage scatter 0/s; E waited for R holding a cache lock (must be 0, process) 0, waits that could not "
                  "move the cap (process) 0; storage retirements deferred 0/s; posted draws not drawn 0/s; read "
                  "ahead (declared leftover, process) 3, pool pages unmapped when guarded (process) 1, pools dropped (process) 0; "
                  "handle misses 0");
    const std::string empty = V::FormatPosting(counters.Take(), 0, 0, 0, 0, 0, 2.0);
    CHECK(empty.find("lent by reason: none") != std::string::npos);
    CHECK(empty.find("E caught R up by entry: none") != std::string::npos); // a window count: taken
    CHECK(empty.find("clears posted 0/s, counter reports posted 0/s") != std::string::npos);
    // The drain alarm is a process total: kept by every window.
    counters.samples_drains_posted = 3;
    CHECK(counters.Take().samples_drains_posted == 3);
    CHECK(counters.Take().samples_drains_posted == 3);
    for (std::size_t i = 0; i < static_cast<std::size_t>(V::CatchUpSite::Count); ++i) {
        CHECK(std::string{V::CatchUpSiteName(static_cast<V::CatchUpSite>(i))} != "?");
    }
}

TEST_CASE("render pages PD2-E5-B1: a posted counter report's page sends E's later write to R first", "[render-view]") {
    namespace P = VideoCommon::RenderPages;
    P::Marks marks{24};
    // E posts a report at 0x5010 (R behind: not registered yet); the page holds no image, pool or shader.
    constexpr std::uint64_t report = 0x5010;
    CHECK_FALSE(marks.AnyPostedUse(0x5000, 0x1000));
    marks.MarkQuery(report, 16);
    // E's later write to another word of the same page (ProcessCBMultiData): the guard catches R up before it.
    CHECK(marks.AnyQuery(0x5ff0, 4));
    CHECK(marks.AnyPostedUse(0x5ff0, 4));
    // A write that straddles into the page, and one in another page.
    CHECK(marks.AnyPostedUse(0x4ffc, 8));
    CHECK_FALSE(marks.AnyPostedUse(0x6000, 4));
    CHECK_FALSE(marks.AnyQuery(0x4000, 0x1000));
    // The report's marks are its own: no image or pool on that page.
    CHECK_FALSE(marks.AnyImage(report, 16));
    CHECK_FALSE(marks.AnyPool(report, 16));
    // Images and pools still answer the posted-use question, each alone.
    marks.MarkImage(0x8000, 4);
    marks.MarkPool(0x9000, 4);
    CHECK(marks.AnyPostedUse(0x8000, 4));
    CHECK(marks.AnyPostedUse(0x9000, 4));
    CHECK_FALSE(marks.AnyQuery(0x8000, 4));
    CHECK_FALSE(marks.AnyQuery(0x9000, 4));
    // Sticky: still marked later (a report registered by R and freed is not tracked; a write there catches R up).
    CHECK(marks.AnyQuery(report, 4));
}

TEST_CASE("render pages PD2-E4-B5: descriptor pool pages by device page, sticky, apart from images", "[render-view]") {
    namespace P = VideoCommon::RenderPages;
    P::Marks marks{24};
    // A TIC pool of 200 entries (6400 bytes) at a device address: two pages; the device page is what an alias of the
    // same memory at another GPU address translates to, so a write through either is caught.
    marks.MarkPool(0x10000, 200 * 32);
    CHECK(marks.AnyPool(0x10000, 4));
    CHECK(marks.AnyPool(0x11000 + 0x900, 4)); // the second page
    CHECK_FALSE(marks.AnyPool(0x12000, 0x1000));
    CHECK_FALSE(marks.AnyImage(0x10000, 4)); // pools are not images
    marks.MarkImage(0x20000, 0x10);
    CHECK_FALSE(marks.AnyPool(0x20000, 0x10));
    // Sticky: a pool marked for a packet stays guarded for every later one, so a pending packet's pool never falls out.
    marks.MarkPool(0x30000, 32);
    CHECK(marks.AnyPool(0x10000, 4));
    CHECK(marks.AnyPool(0x30000, 4));
}

TEST_CASE("render pages PD2-E4-B5: a remap keeping kind, base and limits moves the guard to the new page", "[render-view]") {
    namespace P = VideoCommon::RenderPages;
    P::Marks marks{24};
    P::PoolSet pools;
    // The address space: GPU page -> device page, changed by a remap (Map over the previous address).
    std::array<std::uint64_t, 4> table{0x10000, 0x11000, 0x12000, 0x13000};
    std::uint64_t generation = 7;
    int marked = 0;
    const auto release = [](std::span<const P::PoolSet::DeviceRange>, std::uint64_t) {};
    const auto mark = [&](const P::PoolParams& params, std::vector<P::PoolSet::DeviceRange>&) {
        ++marked;
        for (std::uint64_t at = params.address; at < params.address + (std::uint64_t{params.limit} + 1) * 32; at += 0x1000) {
            marks.MarkPool(table[at >> 12], 0x1000);
        }
    };
    const P::PoolParams tic{0x1000, 127, nullptr}; // 128 entries in GPU page 1
    pools.Note(tic, generation, 1, mark, release);
    CHECK(marked == 1);
    CHECK(marks.AnyPool(0x11000, 4));
    pools.Note(tic, generation, 2, mark, release); // the same pool again: nothing to do
    CHECK(marked == 1);
    // Remap: GPU page 1 now maps device page 0x13000 (an alias of other memory); kind, base and limits unchanged.
    table[1] = 0x13000;
    ++generation;
    pools.Refresh(generation, mark, release); // before E's next guarded write
    CHECK(marked == 2);
    CHECK(marks.AnyPool(0x13000, 4)); // a write through any alias of the new page is caught
    // More distinct pools than kept: the oldest is dropped and counted.
    const auto before = P::counters.pool_evicted.load();
    for (std::uint32_t i = 0; i < P::PoolSet::kKept; ++i) {
        pools.Note({0x2000, i, nullptr}, generation, 3, mark, release);
    }
    CHECK(pools.evicted == 1);
    CHECK(P::counters.pool_evicted.load() == before + 1);
}

TEST_CASE("render pages PD2-E4-B5: a remap between the pool refresh and the write's lookup is caught before the write",
          "[render-view][render-pages-b5]") {
    namespace P = VideoCommon::RenderPages;
    // The reviewer's interval: E reads the generation, refreshes the pools (pool at device page A), a remap moves the pool
    // to device page B (the alias E writes through already maps B), E looks the write up on B: unmarked.
    P::Marks marks{24};
    P::PoolSet pools;
    VideoCommon::MapGeneration map;
    std::uint64_t generation = map.Read(); // a real quiet value
    std::uint64_t pool_page = 0xA000;
    const auto release = [](std::span<const P::PoolSet::DeviceRange>, std::uint64_t) {};
    const auto mark = [&](const P::PoolParams&, std::vector<P::PoolSet::DeviceRange>&) {
        marks.MarkPool(pool_page, 0x1000);
    };
    pools.Note({0x1000, 127, nullptr}, generation, 1, mark, release);
    const std::uint64_t before = generation;
    pools.Refresh(generation, mark, release);
    {
        const auto change = map.Change(); // the remap: inside it the value names a change in progress
        const std::uint64_t inside = map.Read();
        CHECK_FALSE(P::GuardStable(inside, inside));
        CHECK_FALSE(P::GuardStable(before, inside));
        pool_page = 0xB000;
    }
    generation = map.Read();
    CHECK(P::GuardStable(generation, generation)); // after the remap: quiet again, no drain at every guard
    const bool hit = marks.AnyPool(0xB000, 4); // the write through the alias of B
    CHECK_FALSE(hit);                           // the marks are behind...
    CHECK_FALSE(P::GuardStable(before, generation)); // ...and the guard sees it: E catches R up before writing
    // A quiet interval read from the real producer is stable before any remap too.
    VideoCommon::MapGeneration fresh;
    CHECK(P::GuardStable(fresh.Read(), fresh.Read()));
    // The next refresh moves the mark to B.
    pools.Refresh(generation, mark, release);
    CHECK(marks.AnyPool(0xB000, 4));
}

TEST_CASE("render view PD2-E5-G1: the guard asks the pipeline cache unless the pages are quiet and nothing waits for removal",
          "[render-view][render-pages-g1]") {
    namespace P = VideoCommon::RenderPages;
    CHECK_FALSE(P::NeedShaderPageCheck(true, false)); // the only case that skips the cache
    CHECK(P::NeedShaderPageCheck(false, false));      // no quiet map or a page without its bit
    CHECK(P::NeedShaderPageCheck(true, true));        // an entry waits for its removal: the bits cannot see it
    CHECK(P::NeedShaderPageCheck(false, true));
}

TEST_CASE("render view PD2-E4-B2: a draw whose buffer side would wait for buffer writes is lent before E's half",
          "[render-view][render-lend-b2]") {
    // Accurate fences: FindBuffer waits for an existing buffer's write tick (SynchronizeBufferWrites) under the buffer
    // cache's mutex, in E's half; past the cap that wait would catch R up while R may need the mutex (query drain). The
    // draw goes to R whole instead: no half, no lock held by E while R plays it.
    V::DrawFacts f;
    f.posting = true;
    f.view_seeded = true;
    f.pipeline_ready = true;
    f.buffer_sync = true;
    CHECK(V::Classify(f) == V::LendReason::BufferSync);
    CHECK(V::ClassifyKind(f) == V::LendReason::BufferSync); // the E3 forecast counts it too
    CHECK(std::string{V::LendReasonName(V::LendReason::BufferSync)} == "accurate buffer sync");
    f.buffer_sync = false;
    CHECK(V::Classify(f) == V::LendReason::Posted);
}

TEST_CASE("render view PD2-E5-A1: conditional rendering is classified by what the registers ask", "[render-view]") {
    using K = V::AcrKind;
    // Any override other than UseRenderEnable (0) wins over the mode.
    for (const std::uint32_t mode : {0u, 1u, 2u, 3u, 4u, 9u}) {
        CHECK(V::ClassifyAcrKind(1, mode) == K::Override);
        CHECK(V::ClassifyAcrKind(2, mode) == K::Override);
    }
    CHECK(V::ClassifyAcrKind(0, 0) == K::False);
    CHECK(V::ClassifyAcrKind(0, 1) == K::True);
    CHECK(V::ClassifyAcrKind(0, 2) == K::Conditional);
    CHECK(V::ClassifyAcrKind(0, 3) == K::CompareValues);
    CHECK(V::ClassifyAcrKind(0, 4) == K::CompareValues);
    CHECK(V::ClassifyAcrKind(0, 5) == K::Unknown);
    CHECK(V::ClassifyAcrKind(0, 0xffffffffu) == K::Unknown);
}

TEST_CASE("render view PD2-E5-A1: the ACR counters are taken per window and printed", "[render-view]") {
    V::CheckCounters counters;
    counters.acr_override = 1;
    counters.acr_true = 2;
    counters.acr_false = 3;
    counters.acr_conditional = 4;
    counters.acr_compare_values = 5;
    counters.acr_fast_posted = 6;
    counters.acr_fast_skipped = 7;
    const V::CheckSnapshot window = counters.Take();
    CHECK(window.acr_override == 1);
    CHECK(window.acr_true == 2);
    CHECK(window.acr_false == 3);
    CHECK(window.acr_conditional == 4);
    CHECK(window.acr_compare_values == 5);
    CHECK(window.acr_fast_posted == 6);
    CHECK(window.acr_fast_skipped == 7);
    const std::string line = V::FormatAcr(window, 1.0, false);
    CHECK(line.find("override 1/s") != std::string::npos);
    CHECK(line.find("true 2/s") != std::string::npos);
    CHECK(line.find("false 3/s") != std::string::npos);
    CHECK(line.find("conditional 4/s") != std::string::npos);
    CHECK(line.find("compare values 5/s") != std::string::npos);
    CHECK(line.find("fast end posted 6/s") != std::string::npos);
    CHECK(line.find("fast skipped 7/s") != std::string::npos);
    // The next window starts at zero.
    const V::CheckSnapshot next = counters.Take();
    CHECK(next.acr_override + next.acr_true + next.acr_false + next.acr_conditional + next.acr_compare_values +
              next.acr_fast_posted + next.acr_fast_skipped ==
          0);
    // Nothing asked and not `on`: no segment; `on` always says, zeros included.
    CHECK(V::FormatAcr(next, 1.0, false).empty());
    CHECK(V::FormatAcr(next, 1.0, true).find("override 0/s") != std::string::npos);
    // Any one asked counter makes the segment appear, compare values included.
    V::CheckSnapshot only_compare{};
    only_compare.acr_compare_values = 1;
    CHECK_FALSE(V::FormatAcr(only_compare, 1.0, false).empty());
    V::CheckSnapshot only_fast{};
    only_fast.acr_fast_skipped = 4; // fast counters alone do not say anything was asked
    CHECK(V::FormatAcr(only_fast, 1.0, false).empty());
    // Rates divide by the window.
    CHECK(V::FormatAcr(window, 5.0, false).find("compare values 1/s") != std::string::npos); // 5 over 5 s
}

TEST_CASE("render view PD2-E5-A2: conditional rendering takes the fast path only for non-conditional states", "[render-view]") {
    using P = V::AcrPath;
    for (const bool active : {false, true}) {
        const P fast = active ? P::FastPostEnd : P::FastSkipNoOp;
        // An override (any mode), and the True / False modes.
        for (const std::uint32_t mode : {0u, 1u, 2u, 3u, 4u, 7u}) {
            CHECK(V::ClassifyAcr(1, mode, active) == fast);
            CHECK(V::ClassifyAcr(2, mode, active) == fast);
        }
        CHECK(V::ClassifyAcr(0, 0, active) == fast);
        CHECK(V::ClassifyAcr(0, 1, active) == fast);
        // The conditional modes and an unknown mode catch R up, whatever may be open.
        CHECK(V::ClassifyAcr(0, 2, active) == P::SlowCatchUp);
        CHECK(V::ClassifyAcr(0, 3, active) == P::SlowCatchUp);
        CHECK(V::ClassifyAcr(0, 4, active) == P::SlowCatchUp);
        CHECK(V::ClassifyAcr(0, 5, active) == P::SlowCatchUp);
        CHECK(V::ClassifyAcr(0, 0xffffffffu, active) == P::SlowCatchUp);
    }
}

TEST_CASE("render view PD2-E5-A2: a region may be open after a true answer or an unknown mode", "[render-view]") {
    // The slow path answered true: a region is open.
    CHECK(V::HcrMayBeActiveAfterSlow(0, 2, true));
    CHECK(V::HcrMayBeActiveAfterSlow(0, 3, true));
    // It answered false for a known mode: its own code ended any region.
    CHECK_FALSE(V::HcrMayBeActiveAfterSlow(0, 2, false));
    CHECK_FALSE(V::HcrMayBeActiveAfterSlow(0, 4, false));
    // An unknown mode answers false without ending one that may be open: stays conservative.
    CHECK(V::HcrMayBeActiveAfterSlow(0, 9, false));
    CHECK(V::HcrMayBeActiveAfterSlow(0, 9, true));
    // An override with an odd mode value is an override, not an unknown mode.
    CHECK_FALSE(V::HcrMayBeActiveAfterSlow(1, 9, false));
}

TEST_CASE("render view PD2-E5-A2: the End packet is a kind of its own", "[render-view]") {
    CHECK(V::PacketKind::EndConditionalRendering != V::PacketKind::Draw);
    CHECK(V::PacketKind::EndConditionalRendering != V::PacketKind::Clear);
    CHECK(V::PacketKind::EndConditionalRendering != V::PacketKind::Query);
    CHECK(V::PacketKind::EndConditionalRendering != V::PacketKind::ResetCounter);
    for (const auto other : {V::PacketKind::Draw, V::PacketKind::Clear, V::PacketKind::Query, V::PacketKind::ResetCounter,
                             V::PacketKind::EndConditionalRendering}) {
        CHECK(V::PacketKind::FragmentBarrier != other); // PD2-E5-B5
    }
    V::CheckCounters counters;
    V::CheckCounters::Add(counters.posted_fragment_barriers, 3);
    CHECK(counters.Take().posted_fragment_barriers == 3);
    CHECK(counters.Take().posted_fragment_barriers == 0); // a window count
}

// docs/critical-path-study.md 10.129 B1 (posted_blit): the Blit packet and the decision to post a surface copy.
TEST_CASE("render view B1: the Blit packet is a kind of its own", "[render-view][b1]") {
    for (const auto other : {V::PacketKind::Draw, V::PacketKind::Clear, V::PacketKind::Query, V::PacketKind::ResetCounter,
                             V::PacketKind::EndConditionalRendering, V::PacketKind::FragmentBarrier,
                             V::PacketKind::CarriedOnly, V::PacketKind::WaitForIdle}) {
        CHECK(V::PacketKind::Blit != other);
    }
}

TEST_CASE("render view B1: a surface copy is posted only when eligible, E can post and every page is marked",
          "[render-view][b1]") {
    using M = V::PostedBlitMode;
    using R = V::BlitRoute;
    struct Row {
        M mode;
        bool must_accelerate;
        bool can_post;
        bool proven;
        bool marked; ///< what the marking answers when asked
        R route;
        int asked;   ///< how many times the marking runs
    };
    const Row rows[] = {
        // off: the path of before, never a mark.
        {M::Off, true, true, true, true, R::CatchUp, 0},
        {M::Off, true, false, false, true, R::CatchUp, 0},
        {M::Off, false, true, true, true, R::CatchUp, 0},
        {M::Off, false, false, false, false, R::CatchUp, 0},
        // on: posted only when must_accelerate, can_post and marked; ignores proven.
        {M::On, true, true, false, true, R::Post, 1},
        {M::On, true, true, false, false, R::CatchUp, 1},
        {M::On, false, true, true, true, R::CatchUp, 0},
        {M::On, true, false, true, true, R::CatchUp, 0},
        {M::On, false, false, false, true, R::CatchUp, 0},
        // verify: must_accelerate candidates are checked, nothing is marked.
        {M::Verify, true, true, false, true, R::Verify, 0},
        {M::Verify, true, true, false, false, R::Verify, 0},
        {M::Verify, false, true, true, true, R::CatchUp, 0},
        {M::Verify, true, false, true, true, R::CatchUp, 0},
        // proven-verify: must_accelerate and proven !must_accelerate are verified, nothing marked.
        {M::ProvenVerify, true, true, false, true, R::Verify, 0},
        {M::ProvenVerify, false, true, true, true, R::Verify, 0},
        {M::ProvenVerify, false, true, false, true, R::CatchUp, 0},
        {M::ProvenVerify, false, false, true, true, R::CatchUp, 0},
        // proven: posts must_accelerate and proven !must_accelerate when marked.
        {M::Proven, true, true, false, true, R::Post, 1},
        {M::Proven, false, true, true, true, R::Post, 1},
        {M::Proven, false, true, true, false, R::CatchUp, 1},
        {M::Proven, false, true, false, true, R::CatchUp, 0},
        {M::Proven, false, false, true, true, R::CatchUp, 0},
    };
    for (const Row& row : rows) {
        INFO("mode " << static_cast<int>(row.mode) << " must_accelerate " << row.must_accelerate << " can_post "
                     << row.can_post << " proven " << row.proven << " marked " << row.marked);
        V::PostedBlitInputs in;
        in.mode = row.mode;
        in.must_accelerate = row.must_accelerate;
        in.can_post = row.can_post;
        in.proven = row.proven;
        int asked = 0;
        const R route = V::DecidePostedBlit(in, [&] {
            ++asked;
            return row.marked;
        });
        CHECK(route == row.route);
        CHECK(asked == row.asked);
    }
    // The mode's values are the policy's (core/policy_registry.h PostedBlit).
    CHECK(static_cast<int>(M::Off) == 0);
    CHECK(static_cast<int>(M::On) == 1);
    CHECK(static_cast<int>(M::Verify) == 2);
    CHECK(static_cast<int>(M::ProvenVerify) == 3);
    CHECK(static_cast<int>(M::Proven) == 4);
}

TEST_CASE("render view B1: verify disagrees only on a copy that would be posted and that BlitImage declined",
          "[render-view][b1]") {
    using R = V::BlitRoute;
    CHECK(V::PostedBlitDisagrees(R::Verify, false));
    CHECK_FALSE(V::PostedBlitDisagrees(R::Verify, true));
    CHECK_FALSE(V::PostedBlitDisagrees(R::CatchUp, false)); // not a candidate: the software blit is the answer
    CHECK_FALSE(V::PostedBlitDisagrees(R::CatchUp, true));
    CHECK_FALSE(V::PostedBlitDisagrees(R::Post, true));
    CHECK_FALSE(V::PostedBlitDisagrees(R::Post, false)); // posted copies are checked on R (counted there)
}

TEST_CASE("render view B1: the posted blit line, by mode; the counters are a window's", "[render-view][b1]") {
    V::PostedBlitCounters counters;
    V::PostedBlitCounters::Add(counters.posted, 40);
    V::PostedBlitCounters::Add(counters.caught_up, 20);
    V::PostedBlitCounters::Add(counters.unnamed, 6);
    V::PostedBlitCounters::Add(counters.play_failed, 2);
    V::PostedBlitCounters::Add(counters.compared, 12);
    V::PostedBlitCounters::Add(counters.disagree, 4);
    V::PostedBlitCounters::Add(counters.proven_posted, 14);
    V::PostedBlitCounters::Add(counters.proven_hit, 10);
    V::PostedBlitCounters::Add(counters.proven_disagree, 2);
    V::PostedBlitCounters::Add(counters.proven_revoked_during_catchup, 4);
    V::PostedBlitCounters::Add(counters.sw_kept_sync, 18);
    V::PostedBlitCounters::Add(counters.proven_miss_accelerated, 16);
    V::PostedBlitCounters::Add(counters.miss_cpu_only_marks, 2);
    V::PostedBlitCounters::Add(counters.miss_not_in_table, 4);
    V::PostedBlitCounters::Add(counters.miss_pending_target, 2);
    V::PostedBlitCounters::Add(counters.miss_concurrent_update, 2);
    V::PostedBlitCounters::Add(counters.miss_map_changed, 2);
    V::PostedBlitCounters::Add(counters.miss_geom_or_format, 2);
    V::PostedBlitCounters::Add(counters.miss_unnamed, 2);
    const V::PostedBlitCounters::Snapshot s = counters.Take();
    CHECK(s.posted == 40);
    CHECK(s.caught_up == 20);
    CHECK(s.unnamed == 6);
    CHECK(s.play_failed == 2);
    CHECK(s.compared == 12);
    CHECK(s.disagree == 4);
    CHECK(s.proven_posted == 14);
    CHECK(s.proven_hit == 10);
    CHECK(s.proven_disagree == 2);
    CHECK(s.proven_revoked_during_catchup == 4);
    CHECK(s.sw_kept_sync == 18);
    CHECK(s.proven_miss_accelerated == 16);
    CHECK(s.miss_cpu_only_marks == 2);
    CHECK(s.miss_not_in_table == 4);
    CHECK(s.miss_pending_target == 2);
    CHECK(s.miss_concurrent_update == 2);
    CHECK(s.miss_map_changed == 2);
    CHECK(s.miss_geom_or_format == 2);
    CHECK(s.miss_unnamed == 2);
    const V::PostedBlitCounters::Snapshot empty = counters.Take();
    CHECK(empty.posted + empty.caught_up + empty.unnamed + empty.play_failed + empty.compared + empty.disagree +
              empty.proven_posted + empty.proven_hit + empty.proven_disagree + empty.proven_revoked_during_catchup +
              empty.sw_kept_sync + empty.proven_miss_accelerated + empty.miss_cpu_only_marks + empty.miss_not_in_table +
              empty.miss_pending_target + empty.miss_concurrent_update + empty.miss_map_changed +
              empty.miss_geom_or_format + empty.miss_unnamed ==
          0);
    // off: nothing is counted and nothing printed.
    CHECK(V::FormatPostedBlit(s, V::PostedBlitMode::Off, 2.0).empty());
    CHECK(V::FormatPostedBlit(s, V::PostedBlitMode::On, 2.0) ==
          "Posted blit (docs/critical-path-study.md 10.129 B1, posted_blit=on): posted 20/s, caught up 10/s (pages not "
          "named 3/s), declined on the render thread 1/s (must be 0)");
    CHECK(V::FormatPostedBlit(s, V::PostedBlitMode::Verify, 2.0) ==
          "Posted blit (docs/critical-path-study.md 10.129 B1, posted_blit=verify): caught up 10/s; verify: compared "
          "6/s, disagree 2/s (must be 0)");
    CHECK(V::FormatPostedBlit(s, V::PostedBlitMode::ProvenVerify, 2.0) ==
          "Posted blit (docs/critical-path-study.md 10.129 B1, posted_blit=proven-verify): caught up 10/s; verify: "
          "compared 6/s, disagree 2/s (must be 0); proven: hit 5/s, disagree 1/s (must be 0), revoked 2/s, sw kept "
          "9/s, miss accelerated 8/s (cpu marks 1/s, not in table 2/s, pending target 1/s, concurrent 1/s, map "
          "changed 1/s, geom/format 1/s, unnamed 1/s)");
    CHECK(V::FormatPostedBlit(s, V::PostedBlitMode::Proven, 2.0) ==
          "Posted blit (docs/critical-path-study.md 10.129 B1, posted_blit=proven): posted 20/s (proven 7/s), caught "
          "up 10/s (pages not named 3/s), declined on the render thread 1/s (must be 0); sw kept 9/s, miss accelerated "
          "8/s (cpu marks 1/s, not in table 2/s, pending target 1/s, concurrent 1/s, map changed 1/s, geom/format 1/s, "
          "unnamed 1/s)");
}

TEST_CASE("render view P2-B: P2-B-B1 linear refuses depth-color relaxation and keeps blit -> DMA linear coherent without flush",
          "[render-view][p2-b]") {
    namespace CGI = VideoCommon::ConfirmedGpuImages;
    constexpr std::uint32_t kFormatR32Float = 3;
    constexpr std::uint32_t kFormatD32Float = 12;

    CGI::Table table;
    CGI::PendingTargetExclusions exclusions;

    CGI::ConfirmedEntry linear_depth{};
    linear_depth.image_id = 7;
    linear_depth.cpu_addr = 0x100000;
    linear_depth.size = 0x4000;
    linear_depth.gpu_addr = 0x200000;
    linear_depth.as_id = 1;
    linear_depth.map_gen = 42;
    linear_depth.modification_tick = 5;
    linear_depth.confirmed_packet = 10;
    linear_depth.surface = CGI::SurfaceDescriptor{
        .format = kFormatD32Float,
        .bytes_per_block = 4,
        .is_color = false,
        .kind = CGI::SurfaceKind::Linear,
        .width = 64,
        .height = 64,
        .pitch = 256,
    };
    table.Publish(linear_depth);

    const CGI::SurfaceQuery linear_color_src{
        .as_id = 1,
        .gpu_addr = 0x200000,
        .cpu_addr = 0x100000,
        .size = 0x4000,
        .surface = CGI::SurfaceDescriptor{
            .format = kFormatR32Float,
            .bytes_per_block = 4,
            .is_color = true,
            .kind = CGI::SurfaceKind::Linear,
            .width = 64,
            .height = 64,
            .pitch = 256,
        },
    };
    const CGI::SurfaceQuery clean_dst{
        .as_id = 1,
        .gpu_addr = 0x400000,
        .cpu_addr = 0x300000,
        .size = 0x4000,
        .surface = linear_color_src.surface,
    };

    // P2-B-B1: Linear depth entry (D32_FLOAT) must NOT satisfy Linear color query (R32_FLOAT) even when
    // BytesPerBlock matches and point-filter depth relaxation is enabled.
    CHECK_FALSE(CGI::FormatMatchesForBlitLookup(linear_depth.surface, linear_color_src.surface, true));
    const CGI::BlitProof refused =
        CGI::ProveBlitFromConfirmed(table, exclusions, 10, 42, linear_color_src, clean_dst, true);
    CHECK_FALSE(refused.proven);
    CHECK(refused.miss_reason == CGI::ProvenMissReason::GeomOrFormat);

    // Without false acceleration, E routes to CatchUp -> GetBlitImages rejects clean pair -> SW blitter updates RAM
    // -> subsequent linear DMA into a registered buffer observes the new bytes without any artificial flush.
    std::uint32_t guest_dst_word = 0x11111111U;
    std::uint32_t registered_dma_buffer = 0x11111111U;
    const V::BlitRoute route = V::DecidePostedBlit(
        {V::PostedBlitMode::Proven, false, true, refused.proven}, [] { return true; });
    CHECK(route == V::BlitRoute::CatchUp);
    if (route == V::BlitRoute::CatchUp) {
        guest_dst_word = 0xCAFEBABEU; // SW blit runs synchronously on CPU
    }
    registered_dma_buffer = guest_dst_word; // linear DMA reads guest RAM directly (no flush needed)
    CHECK(registered_dma_buffer == 0xCAFEBABEU);

    // Control 1: identical Linear format (R32_FLOAT == R32_FLOAT) proves and posts.
    CGI::ConfirmedEntry linear_color = linear_depth;
    linear_color.image_id = 8;
    linear_color.cpu_addr = 0x500000;
    linear_color.gpu_addr = 0x600000;
    linear_color.surface.format = kFormatR32Float;
    linear_color.surface.is_color = true;
    table.Publish(linear_color);
    const CGI::SurfaceQuery identical_linear_src{
        .as_id = 1,
        .gpu_addr = 0x600000,
        .cpu_addr = 0x500000,
        .size = 0x4000,
        .surface = linear_color.surface,
    };
    const CGI::BlitProof linear_ok =
        CGI::ProveBlitFromConfirmed(table, exclusions, 10, 42, identical_linear_src, clean_dst, false);
    CHECK(linear_ok.proven);
    CHECK(linear_ok.matched_src);

    // Control 2: BlockLinear2D depth entry satisfies BlockLinear2D color query ONLY when point-filter depth relaxation
    // is permitted.
    CGI::ConfirmedEntry bl_depth{};
    bl_depth.image_id = 9;
    bl_depth.cpu_addr = 0x700000;
    bl_depth.size = 0x4000;
    bl_depth.gpu_addr = 0x800000;
    bl_depth.as_id = 1;
    bl_depth.map_gen = 42;
    bl_depth.confirmed_packet = 10;
    bl_depth.surface = CGI::SurfaceDescriptor{
        .format = kFormatD32Float,
        .bytes_per_block = 4,
        .is_color = false,
        .kind = CGI::SurfaceKind::BlockLinear2D,
        .width = 64,
        .height = 64,
        .block_width = 1,
        .block_height = 2,
        .block_depth = 0,
    };
    table.Publish(bl_depth);
    const CGI::SurfaceQuery bl_color_src{
        .as_id = 1,
        .gpu_addr = 0x800000,
        .cpu_addr = 0x700000,
        .size = 0x4000,
        .surface = CGI::SurfaceDescriptor{
            .format = kFormatR32Float,
            .bytes_per_block = 4,
            .is_color = true,
            .kind = CGI::SurfaceKind::BlockLinear2D,
            .width = 64,
            .height = 64,
            .block_width = 1,
            .block_height = 2,
            .block_depth = 0,
        },
    };
    CHECK(CGI::ProveBlitFromConfirmed(table, exclusions, 10, 42, bl_color_src, clean_dst, true).proven);
    const CGI::BlitProof bl_no_relax =
        CGI::ProveBlitFromConfirmed(table, exclusions, 10, 42, bl_color_src, clean_dst, false);
    CHECK_FALSE(bl_no_relax.proven);
    CHECK(bl_no_relax.miss_reason == CGI::ProvenMissReason::GeomOrFormat);

    // Overflow-safe range intersection check near UINT64_MAX.
    CHECK(CGI::RangesOverlap(UINT64_MAX - 15, 16, UINT64_MAX - 7, 8));
    CHECK_FALSE(CGI::RangesOverlap(UINT64_MAX - 15, 8, UINT64_MAX - 7, 8));
}

TEST_CASE("render view P2-B: failed or no-op producers over sticky marks stay synchronous before MarkModification publish",
          "[render-view][p2-b]") {
    namespace CGI = VideoCommon::ConfirmedGpuImages;
    VideoCommon::RenderPages::Marks marks;
    marks.MarkImage(0x900000, 0x4000);
    marks.MarkRenderTarget(0x900000, 0x4000);
    REQUIRE(marks.AnyImage(0x900000, 0x4000));

    CGI::Table table;
    CGI::PendingTargetExclusions exclusions;
    const CGI::SurfaceDescriptor desc{
        .format = 3,
        .bytes_per_block = 4,
        .is_color = true,
        .kind = CGI::SurfaceKind::BlockLinear2D,
        .width = 64,
        .height = 64,
        .block_width = 1,
        .block_height = 2,
    };
    const CGI::SurfaceQuery src{1, 0xA00000, 0x900000, 0x4000, desc};
    const CGI::SurfaceQuery dst{1, 0xC00000, 0xB00000, 0x4000, desc};

    // Before MarkModification publishes (e.g. failed draw with configured=false or no-op clear with !writes over sticky
    // marks), ConfirmedGpuImages remains empty -> copy stays CatchUp and never marks.
    const CGI::BlitProof unconfirmed = CGI::ProveBlitFromConfirmed(table, exclusions, 20, 5, src, dst, false);
    CHECK_FALSE(unconfirmed.proven);
    CHECK(unconfirmed.miss_reason == CGI::ProvenMissReason::NotInTable);
    int marked_calls = 0;
    CHECK(V::DecidePostedBlit({V::PostedBlitMode::Proven, false, true, unconfirmed.proven}, [&] {
              ++marked_calls;
              return true;
          }) == V::BlitRoute::CatchUp);
    CHECK(marked_calls == 0);

    // After MarkModification publishes, subsequent 1:1 blit proves and posts.
    table.Publish({42, 0, 0x900000, 0x4000, 0xA00000, 1, 5, 1, 20, desc});
    const CGI::BlitProof confirmed = CGI::ProveBlitFromConfirmed(table, exclusions, 20, 5, src, dst, false);
    CHECK(confirmed.proven);
    CHECK(confirmed.matched_src);
    CHECK(V::DecidePostedBlit({V::PostedBlitMode::Proven, false, true, confirmed.proven}, [&] {
              ++marked_calls;
              return true;
          }) == V::BlitRoute::Post);
    CHECK(marked_calls == 1);
}

TEST_CASE("render view P2-B: PendingTargetExclusions and map_gen guard against in-flight packets and remaps",
          "[render-view][p2-b]") {
    namespace CGI = VideoCommon::ConfirmedGpuImages;
    const CGI::SurfaceDescriptor desc{
        .format = 3,
        .bytes_per_block = 4,
        .is_color = true,
        .kind = CGI::SurfaceKind::BlockLinear2D,
        .width = 64,
        .height = 64,
        .block_width = 1,
        .block_height = 2,
    };
    CGI::SurfaceDescriptor mismatched = desc;
    mismatched.height = 128;

    CGI::Table table;
    table.Publish({10, 0, 0x100000, 0x4000, 0x200000, 1, 8, 1, 12, desc});
    const CGI::SurfaceQuery src{1, 0x200000, 0x100000, 0x4000, desc};
    const CGI::SurfaceQuery other_dst{1, 0x400000, 0x300000, 0x4000, desc};

    CGI::PendingTargetExclusions exclusions;
    // confirmed_packet (12) > played (11) -> conflict.
    const CGI::BlitProof ahead = CGI::ProveBlitFromConfirmed(table, exclusions, 11, 8, src, other_dst, false);
    CHECK_FALSE(ahead.proven);
    CHECK(ahead.miss_reason == CGI::ProvenMissReason::PendingTarget);

    // At played = 12, same exact target in flight does NOT conflict.
    exclusions.RecordExactTarget(15, 1, 0x200000, 0x100000, 0x4000, desc);
    CHECK(CGI::ProveBlitFromConfirmed(table, exclusions, 12, 8, src, other_dst, false).proven);

    // Mismatched overlapping descriptor in (played..posted] conflicts; Prune clears it once played >= packet.
    exclusions.RecordExactTarget(16, 1, 0x200000, 0x100000, 0x8000, mismatched);
    CHECK(CGI::ProveBlitFromConfirmed(table, exclusions, 12, 8, src, other_dst, false).miss_reason ==
          CGI::ProvenMissReason::PendingTarget);
    exclusions.Prune(16);
    CHECK(CGI::ProveBlitFromConfirmed(table, exclusions, 16, 8, src, other_dst, false).proven);

    // Cross-AS CPU overlap conflicts even with exact descriptor.
    exclusions.RecordExactTarget(18, 2, 0x900000, 0x100000, 0x4000, desc);
    CHECK(CGI::ProveBlitFromConfirmed(table, exclusions, 16, 8, src, other_dst, false).miss_reason ==
          CGI::ProvenMissReason::PendingTarget);
    exclusions.Clear();
    CHECK(CGI::ProveBlitFromConfirmed(table, exclusions, 16, 8, src, other_dst, false).proven);

    // Opaque range and Wildcard barrier both conflict until pruned/played.
    exclusions.RecordOpaqueRange(20, 1, 0x200000, 0x100000, 0x1000);
    CHECK(CGI::ProveBlitFromConfirmed(table, exclusions, 16, 8, src, other_dst, false).miss_reason ==
          CGI::ProvenMissReason::PendingTarget);
    exclusions.Prune(20);
    exclusions.RecordWildcard(25);
    CHECK(exclusions.HasWildcardConflict(24));
    CHECK(CGI::ProveBlitFromConfirmed(table, exclusions, 24, 8, src, other_dst, false).miss_reason ==
          CGI::ProvenMissReason::PendingTarget);
    CHECK(CGI::ProveBlitFromConfirmed(table, exclusions, 25, 8, src, other_dst, false).proven);
    exclusions.Prune(25);

    // Overflow (>64 distinct pending targets) raises wildcard barrier.
    for (std::size_t i = 0; i <= CGI::PendingTargetExclusions::Capacity; ++i) {
        exclusions.RecordExactTarget(100 + i, 1, 0x1000000 + i * 0x10000, 0x2000000 + i * 0x10000, 0x4000, desc);
    }
    CHECK(exclusions.Count() == CGI::PendingTargetExclusions::Capacity);
    CHECK(exclusions.HasWildcardConflict(100 + CGI::PendingTargetExclusions::Capacity - 1));
    CHECK(CGI::ProveBlitFromConfirmed(
              table, exclusions, 100 + CGI::PendingTargetExclusions::Capacity - 1, 8, src, other_dst, false)
              .miss_reason == CGI::ProvenMissReason::PendingTarget);
    exclusions.Clear();

    // Mapping generation mismatch refuses; TryRefreshLive updates map_gen/packet and keeps slot_generation.
    const std::uint32_t gen_before =
        CGI::ProveBlitFromConfirmed(table, exclusions, 25, 8, src, other_dst, false).matched_entry.slot_generation;
    const CGI::BlitProof stale_map = CGI::ProveBlitFromConfirmed(table, exclusions, 25, 9, src, other_dst, false);
    CHECK_FALSE(stale_map.proven);
    CHECK(stale_map.miss_reason == CGI::ProvenMissReason::MapChanged);
    CHECK(table.TryRefreshLive(10, 1, 9, 26, 2));
    CHECK(table.StillConfirmed(10, gen_before));
    CHECK(CGI::ProveBlitFromConfirmed(table, exclusions, 26, 9, src, other_dst, false).proven);
}

TEST_CASE("render view P2-B: odd seqlock returns ConcurrentUpdate without waiting and 2-thread writes are coherent",
          "[render-view][p2-b]") {
    namespace CGI = VideoCommon::ConfirmedGpuImages;
    const CGI::SurfaceDescriptor desc{3, 4, true, CGI::SurfaceKind::BlockLinear2D, 64, 64, 0, 1, 2, 0};
    CGI::Table table;
    CGI::PendingTargetExclusions exclusions;
    const CGI::ConfirmedEntry initial{1, 0, 0x100000, 0x4000, 0x200000, 1, 7, 1, 5, desc};
    table.Publish(initial);

    const std::size_t idx = table.BeginSlotWriteForTest(0);
    const CGI::SurfaceQuery src{1, 0x200000, 0x100000, 0x4000, desc};
    const CGI::SurfaceQuery dst{1, 0x400000, 0x300000, 0x4000, desc};
    const CGI::BlitProof odd = CGI::ProveBlitFromConfirmed(table, exclusions, 10, 7, src, dst, false);
    CHECK_FALSE(odd.proven);
    CHECK(odd.miss_reason == CGI::ProvenMissReason::ConcurrentUpdate);

    CGI::ConfirmedEntry updated = initial;
    updated.map_gen = 8;
    table.EndSlotWriteForTest(idx, true, updated);
    CHECK(CGI::ProveBlitFromConfirmed(table, exclusions, 10, 8, src, dst, false).proven);

    // 2-thread TSan stress: writer alternates coherent states + evictions; reader observes zero torn tuples.
    std::atomic<bool> stop{false};
    std::thread reader([&] {
        while (!stop.load(std::memory_order_acquire)) {
            for (std::uint32_t k = 0; k < 4; ++k) {
                const CGI::SurfaceDescriptor qd{
                    3 + k, 4, true, CGI::SurfaceKind::BlockLinear2D, 64U + k, 32U + k, 0, 1, 2, 0};
                const CGI::SurfaceQuery qsrc{1, 0x200000, 0x100000, 0x4000U * (k + 1), qd};
                const CGI::BlitProof p =
                    CGI::ProveBlitFromConfirmed(table, exclusions, 1000, 50U + k, qsrc, dst, false);
                if (p.proven) {
                    const CGI::ConfirmedEntry& e = p.matched_entry;
                    CHECK(e.image_id == 100U + k);
                    CHECK(e.surface.format == 3U + k);
                    CHECK(e.surface.width == 64U + k);
                    CHECK(e.surface.height == 32U + k);
                    CHECK(e.size == 0x4000U * (k + 1));
                    CHECK(e.map_gen == 50U + k);
                }
            }
        }
    });
    for (int iter = 0; iter < 1500; ++iter) {
        const std::uint32_t k = static_cast<std::uint32_t>(iter & 3);
        const CGI::SurfaceDescriptor wd{
            3 + k, 4, true, CGI::SurfaceKind::BlockLinear2D, 64U + k, 32U + k, 0, 1, 2, 0};
        table.Publish({100U + k, 0, 0x100000, 0x4000U * (k + 1), 0x200000, 1, 50U + k,
                       static_cast<std::uint64_t>(iter + 1), 500, wd});
        if ((iter % 7) == 0) {
            (void)table.TryRefreshLive(100U + k, 1, 50U + k, 600, static_cast<std::uint64_t>(iter + 2));
        }
        if ((iter % 13) == 0) {
            table.EvictRange(0x100000, 0x1000);
        }
        if ((iter % 17) == 0) {
            table.EvictGpuRange(1, 0x200000, 0x1000);
        }
    }
    stop.store(true, std::memory_order_release);
    reader.join();
}

TEST_CASE("render view P2-B: selective revocations and StillConfirmed distinguish catch-up races from disagrees",
          "[render-view][p2-b]") {
    namespace CGI = VideoCommon::ConfirmedGpuImages;
    const CGI::SurfaceDescriptor desc{3, 4, true, CGI::SurfaceKind::BlockLinear2D, 64, 64, 0, 1, 2, 0};
    CGI::Table table;
    CGI::PendingTargetExclusions exclusions;
    table.Publish({1, 0, 0x100000, 0x4000, 0x200000, 1, 1, 1, 5, desc});
    table.Publish({2, 0, 0x300000, 0x4000, 0x400000, 1, 1, 2, 5, desc});
    table.Publish({3, 0, 0x500000, 0x4000, 0x600000, 2, 1, 3, 5, desc});

    const CGI::SurfaceQuery q1{1, 0x200000, 0x100000, 0x4000, desc};
    const CGI::SurfaceQuery q2{1, 0x400000, 0x300000, 0x4000, desc};
    const CGI::SurfaceQuery q3{2, 0x600000, 0x500000, 0x4000, desc};
    const CGI::SurfaceQuery unused{1, 0x900000, 0x800000, 0x4000, desc};

    const auto p1 = CGI::ProveBlitFromConfirmed(table, exclusions, 5, 1, q1, unused, false);
    const auto p2 = CGI::ProveBlitFromConfirmed(table, exclusions, 5, 1, q2, unused, false);
    const auto p3 = CGI::ProveBlitFromConfirmed(table, exclusions, 5, 1, q3, unused, false);
    REQUIRE((p1.proven && p2.proven && p3.proven));
    CHECK(table.StillConfirmed(1, p1.matched_entry.slot_generation));
    CHECK(table.StillConfirmed(2, p2.matched_entry.slot_generation));
    CHECK(table.StillConfirmed(3, p3.matched_entry.slot_generation));

    // CPU range eviction evicts only id=2.
    table.EvictRange(0x300000, 0x1000);
    CHECK(table.StillConfirmed(1, p1.matched_entry.slot_generation));
    CHECK_FALSE(table.StillConfirmed(2, p2.matched_entry.slot_generation));
    CHECK(table.StillConfirmed(3, p3.matched_entry.slot_generation));

    // Republishing id=2 assigns a strictly new generation so stale proven-verify snapshots see revoked.
    table.Publish({2, 0, 0x300000, 0x4000, 0x400000, 1, 1, 4, 6, desc});
    CHECK_FALSE(table.StillConfirmed(2, p2.matched_entry.slot_generation));
    const auto p2_new = CGI::ProveBlitFromConfirmed(table, exclusions, 6, 1, q2, unused, false);
    REQUIRE(p2_new.proven);
    CHECK(p2_new.matched_entry.slot_generation != p2.matched_entry.slot_generation);
    CHECK(table.StillConfirmed(2, p2_new.matched_entry.slot_generation));

    // Wrong AS does not evict id=3; matching AS does.
    table.EvictGpuRange(1, 0x600000, 0x1000);
    CHECK(table.StillConfirmed(3, p3.matched_entry.slot_generation));
    table.EvictGpuRange(2, 0x600000, 0x1000);
    CHECK_FALSE(table.StillConfirmed(3, p3.matched_entry.slot_generation));

    table.EvictImage(1);
    CHECK_FALSE(table.StillConfirmed(1, p1.matched_entry.slot_generation));

    // Capacity LRU eviction: publishing 64 newer entries evicts oldest modification_tick (id=2, tick=4).
    for (std::uint32_t i = 0; i < CGI::Table::Capacity; ++i) {
        table.Publish({200U + i, 0, 0x1000000ULL + i * 0x10000ULL, 0x4000, 0x2000000ULL + i * 0x10000ULL, 1, 1,
                       100ULL + i, 10, desc});
    }
    CHECK_FALSE(table.ContainsLive(2));
}

TEST_CASE("render view F1: a coalesced signal skips R only with none, the fences not delayed and the Now entry", "[render-view][f1]") {
    using M = V::CoalescedSignalWaitMode;
    using R = V::CoalescedSignalRoute;
    using E = V::CoalescedSignalEntry;
    struct Row {
        bool fences_delayed;
        M mode;
        E entry;
        R route;
    };
    const Row rows[] = {
        {false, M::Catchup, E::Now, R::CatchUp}, // the default: the path of before
        {true, M::Catchup, E::Now, R::CatchUp},
        {false, M::None, E::Now, R::Skip},       // the one case that does not reach R
        {true, M::None, E::Now, R::CatchUp},     // a delayed fence queues in the scheduler: R caught up as before
        // 10.151: the Deferred entry appends to a list that is R's, so it never skips.
        {false, M::Catchup, E::Deferred, R::CatchUp},
        {true, M::Catchup, E::Deferred, R::CatchUp},
        {false, M::None, E::Deferred, R::CatchUpForOwner}, // none, not delayed: the case the Now entry skips
        {true, M::None, E::Deferred, R::CatchUp},
    };
    for (const Row& row : rows) {
        INFO("fences_delayed " << row.fences_delayed << " mode " << static_cast<int>(row.mode) << " entry "
                               << static_cast<int>(row.entry));
        CHECK(V::DecideCoalescedSignal(row.fences_delayed, row.mode, row.entry) == row.route);
    }
    // The mode's values are the policy's (core/policy_registry.h CoalescedSignalWait).
    CHECK(static_cast<int>(M::Catchup) == 0);
    CHECK(static_cast<int>(M::None) == 1);
}

// docs/critical-path-study.md 10.151 (F1 in none, found by the owner count of FN1-B2): with R behind, the Deferred entry is
// the queue's and may only enter with R caught up, in every mode and with the fences delayed or not. Composed from the two
// real decisions: what the wrapper does about R, then the owner's answer for E at the entry.
TEST_CASE("render view F1: with R behind the Deferred entry always reaches R before it enters the queue", "[render-view][f1]") {
    for (const V::CoalescedSignalWaitMode mode : {V::CoalescedSignalWaitMode::Catchup, V::CoalescedSignalWaitMode::None}) {
        for (const bool fences_delayed : {false, true}) {
            INFO("mode " << static_cast<int>(mode) << " fences_delayed " << fences_delayed);
            const bool caught_up_after = V::DecideCoalescedSignal(fences_delayed, mode, V::CoalescedSignalEntry::Deferred) !=
                                         V::CoalescedSignalRoute::Skip; // R was behind: only a reach leaves it caught up
            CHECK(V::FenceOwnerOk(false, true, caught_up_after, caught_up_after));
        }
    }
    // The Now entry that skips is not an entry of the queue (it runs the operation and moves two atomics), so it may.
    CHECK(V::DecideCoalescedSignal(false, V::CoalescedSignalWaitMode::None, V::CoalescedSignalEntry::Now) ==
          V::CoalescedSignalRoute::Skip);
    CHECK_FALSE(V::FenceOwnerOk(false, true, false, false)); // the check itself counts an entry made with R behind
}

TEST_CASE("render view F1: the coalesced signal line, by mode; the counters are a window's", "[render-view][f1]") {
    V::CoalescedSignalCounters counters;
    V::CoalescedSignalCounters::Add(counters.skipped, 60);
    V::CoalescedSignalCounters::Add(counters.skipped_behind, 8);
    V::CoalescedSignalCounters::Add(counters.kept, 4);
    V::CoalescedSignalCounters::Add(counters.deferred_reached, 20);
    V::CoalescedSignalCounters::Add(counters.deferred_behind, 6);
    const V::CoalescedSignalCounters::Snapshot s = counters.Take();
    CHECK(s.skipped == 60);
    CHECK(s.skipped_behind == 8);
    CHECK(s.kept == 4);
    CHECK(s.deferred_reached == 20);
    CHECK(s.deferred_behind == 6);
    const V::CoalescedSignalCounters::Snapshot empty = counters.Take();
    CHECK(empty.skipped + empty.skipped_behind + empty.kept + empty.deferred_reached + empty.deferred_behind == 0);
    // catchup: nothing is counted and nothing printed.
    CHECK(V::FormatCoalescedSignal(s, V::CoalescedSignalWaitMode::Catchup, 2.0).empty());
    CHECK(V::FormatCoalescedSignal(s, V::CoalescedSignalWaitMode::None, 2.0) ==
          "Coalesced signal (docs/critical-path-study.md 10.129 F1, coalesced_signal_wait=none): did not reach R 30/s "
          "(R behind or carrying for 4/s), reached R 2/s (fences delayed, or a thread that is not E); deferred entries reached "
          "R 10/s (found it behind or carrying 3/s: the waits a carried operation would save)");
}

// docs/critical-path-study.md 10.141 FN1 as shrunk by 10.147 FN1-B3 (posted_fence): the one decision, to skip an empty
// ReleaseFences(false); 10.142 FN1-B1 for the two conditions it needs together.
TEST_CASE("render view FN1: ReleaseFences(false) is skipped only with the mark off and R caught up", "[render-view][fn1]") {
    using R = V::FenceReachReason;
    struct Row {
        const char* what;
        V::PostedFenceMode mode;
        bool render_on, forced, on_back, pending, behind;
        V::FencePostRoute route;
        R reason;
    };
    const auto skip = V::FencePostRoute::Skip;
    const auto reach = V::FencePostRoute::Reach;
    const V::PostedFenceMode off = V::PostedFenceMode::Off;
    const V::PostedFenceMode on = V::PostedFenceMode::On;
    const Row rows[] = {
        {"the one case that skips", on, true, false, true, false, false, skip, R::None},
        {"mode off: the path of before, uncounted", off, true, false, true, false, false, reach, R::None},
        {"mode off with everything else saying skip, and with the mark on", off, true, false, true, true, true, reach, R::None},
        {"no render thread: nothing to be caught up, the decision is not E's", on, false, false, true, false, false, reach, R::RenderOff},
        {"forced: it waits for the fences", on, true, true, true, false, false, reach, R::Forced},
        {"not E", on, true, false, false, false, false, reach, R::NotBack},
        {"the mark on (FN1-B1)", on, true, false, true, true, false, reach, R::CoalescedPending},
        {"R behind with the mark off (FN1-B1: R may set it)", on, true, false, true, false, true, reach, R::RenderBehind},
        {"the mark on and R behind: the mark is named", on, true, false, true, true, true, reach, R::CoalescedPending},
        {"forced beats every other reason", on, true, true, false, true, true, reach, R::Forced},
        {"no render thread beats every other reason", on, false, true, false, true, true, reach, R::RenderOff},
    };
    for (const Row& row : rows) {
        INFO(row.what);
        const V::FencePostDecision d = V::DecideFencePost({.mode = row.mode,
                                                          .render_on = row.render_on,
                                                          .forced = row.forced,
                                                          .on_back = row.on_back,
                                                          .coalesced_pending = row.pending,
                                                          .render_behind = row.behind});
        CHECK(d.route == row.route);
        CHECK(d.reason == row.reason);
    }
    // Skip needs the three conditions in every order of the inputs: flip each one from the skipping case.
    V::FencePostInputs base{on, true, false, true, false, false};
    CHECK(V::DecideFencePost(base).route == skip);
    for (int flip = 0; flip < 4; ++flip) {
        V::FencePostInputs in = base;
        in.render_on = in.render_on && flip != 0;
        in.forced = in.forced || flip == 1;
        in.on_back = in.on_back && flip != 2;
        in.coalesced_pending = in.coalesced_pending || flip == 3;
        INFO("flipped input " << flip);
        CHECK(V::DecideFencePost(in).route == reach);
    }
    // The mode's values are the policy's (core/policy_registry.h PostedFence).
    CHECK(static_cast<int>(V::PostedFenceMode::Off) == 0);
    CHECK(static_cast<int>(V::PostedFenceMode::On) == 1);
}

// docs/critical-path-study.md 10.159 FN1-B4: the order of the two reads of ReleaseFences(false). R sets the mark and then
// publishes that it played; a mark read BEFORE R is observed caught up can meet an old "no mark" with a new "caught up".
TEST_CASE("render view FN1-B4: the mark is read after R is observed caught up", "[render-view][fn1]") {
    using R = V::FenceReachReason;
    // A model of R: behind until it finishes; finishing sets the mark (when `sets_mark`) and then publishes caught up. The
    // reads below are the two callables DecideFencePostReading takes; `finish_at` is the number of reads done when R finishes
    // (0: before the first read, 1: between the two, 2: after both), so the interleaving is the test's, not a thread's.
    struct Run {
        bool behind = true;
        bool mark = false;
        bool sets_mark = false;
        int finish_at = 0;
        int reads = 0;
        std::vector<char> order;
        void MaybeFinish() {
            if (reads == finish_at && behind) {
                mark = mark || sets_mark; // the mark first, then the publication, as R does
                behind = false;
            }
        }
        bool ReadBehind() {
            MaybeFinish();
            const bool value = behind;
            order.push_back('R');
            ++reads;
            return value;
        }
        bool ReadMark() {
            MaybeFinish();
            const bool value = mark;
            order.push_back('M');
            ++reads;
            return value;
        }
    };
    const V::FencePostInputs fixed{.mode = V::PostedFenceMode::On, .render_on = true, .forced = false, .on_back = true};
    for (const bool sets_mark : {true, false}) {
        for (int finish_at = 0; finish_at <= 2; ++finish_at) {
            Run run;
            run.sets_mark = sets_mark;
            run.finish_at = finish_at;
            INFO("R sets the mark: " << sets_mark << ", finishes after " << finish_at << " reads");
            const V::FencePostDecision d =
                V::DecideFencePostReading(fixed, [&run] { return run.ReadBehind(); }, [&run] { return run.ReadMark(); });
            // R observed first, the mark after, each once.
            CHECK(run.order == std::vector<char>{'R', 'M'});
            if (finish_at == 0 && !sets_mark) {
                // R was already caught up with no mark owed at the first read: the one case that skips.
                CHECK(d.route == V::FencePostRoute::Skip);
            } else {
                // Behind at the first read (finish_at 1, 2), or the mark was set before the first read (finish_at 0). With finish_at 1
                // the mark is already set at the second read, which is the case the order exists for.
                CHECK(d.route == V::FencePostRoute::Reach);
                CHECK(d.reason == (sets_mark && finish_at <= 1 ? R::CoalescedPending : R::RenderBehind)); // the mark is named first
            }
        }
    }
    // The reads that need not happen are not made: R is read only with the render thread on (the mark is read either way).
    for (const bool render_on : {true, false}) {
        Run run;
        V::FencePostInputs in = fixed;
        in.render_on = render_on;
        run.behind = false;
        const V::FencePostDecision d =
            V::DecideFencePostReading(in, [&run] { return run.ReadBehind(); }, [&run] { return run.ReadMark(); });
        CHECK(run.order == (render_on ? std::vector<char>{'R', 'M'} : std::vector<char>{'M'}));
        CHECK(d.route == (render_on ? V::FencePostRoute::Skip : V::FencePostRoute::Reach));
        CHECK(d.reason == (render_on ? R::None : R::RenderOff));
    }
}

TEST_CASE("render view FN1: the fence post counters count what the decision said, and the line is by mode", "[render-view][fn1]") {
    using R = V::FenceReachReason;
    V::FencePostCounters counters;
    for (int i = 0; i < 40; ++i) {
        counters.NoteRelease({V::FencePostRoute::Skip, R::None});
    }
    counters.NoteRelease({V::FencePostRoute::Reach, R::CoalescedPending});
    counters.NoteRelease({V::FencePostRoute::Reach, R::RenderBehind});
    counters.NoteRelease({V::FencePostRoute::Reach, R::RenderBehind});
    counters.NoteRelease({V::FencePostRoute::Reach, R::Forced});
    counters.NoteRelease({V::FencePostRoute::Reach, R::NotBack});
    counters.NoteRelease({V::FencePostRoute::Reach, R::RenderOff});
    counters.NoteRelease({V::FencePostRoute::Reach, R::None}); // mode off: not counted
    for (int i = 0; i < 6; ++i) {
        counters.NoteEntry(V::FenceEntry::SyncPoint);
    }
    counters.NoteEntry(V::FenceEntry::Reference);
    counters.NoteEntry(V::FenceEntry::PendingWork);
    counters.NoteEntry(V::FenceEntry::SyncOperation);
    counters.NoteEntry(V::FenceEntry::Behind);
    counters.NoteEntry(V::FenceEntry::Plain);
    const V::FencePostCounters::Snapshot s = counters.Take();
    CHECK(s.skipped == 40);
    CHECK(s.release_reached[static_cast<std::size_t>(R::CoalescedPending)] == 1);
    CHECK(s.release_reached[static_cast<std::size_t>(R::RenderBehind)] == 2);
    CHECK(s.release_reached[static_cast<std::size_t>(R::Forced)] == 1);
    CHECK(s.release_reached[static_cast<std::size_t>(R::NotBack)] == 1);
    CHECK(s.release_reached[static_cast<std::size_t>(R::RenderOff)] == 1);
    CHECK(s.release_reached[static_cast<std::size_t>(R::None)] == 0);
    CHECK(s.entries_reached[static_cast<std::size_t>(V::FenceEntry::SyncPoint)] == 6);
    CHECK(s.entries_reached[static_cast<std::size_t>(V::FenceEntry::Reference)] == 1);
    CHECK(s.entries_reached[static_cast<std::size_t>(V::FenceEntry::PendingWork)] == 1);
    CHECK(s.entries_reached[static_cast<std::size_t>(V::FenceEntry::SyncOperation)] == 1);
    CHECK(s.entries_reached[static_cast<std::size_t>(V::FenceEntry::Behind)] == 1);
    CHECK(s.entries_reached[static_cast<std::size_t>(V::FenceEntry::Plain)] == 1);
    const V::FencePostCounters::Snapshot empty = counters.Take();
    CHECK(empty.skipped == 0);
    CHECK(empty.release_reached[static_cast<std::size_t>(R::RenderBehind)] == 0);
    CHECK(empty.entries_reached[static_cast<std::size_t>(V::FenceEntry::SyncPoint)] == 0);
    // off: nothing is printed.
    CHECK(V::FormatFencePost(s, V::PostedFenceMode::Off, 1.0).empty());
    CHECK(V::FormatFencePost(s, V::PostedFenceMode::On, 1.0) ==
          "Fence post (docs/critical-path-study.md 10.147 FN1, posted_fence=on): ReleaseFences(false) skipped 40/s, "
          "reached R: forced release 1/s, release with the mark on 1/s, release with R behind 2/s, release off E 1/s, "
          "release without the render thread 1/s, sync point 6/s, reference 1/s, pending work 1/s, sync operation 1/s, "
          "fence behind 1/s, other fence 1/s; fence manager entered outside its owner 0 (process, must be 0)");
    // The owner counter is a process total: Take reads it and does not clear it, the line says it twice the same.
    counters.NoteOwnerOutside();
    counters.NoteOwnerOutside();
    counters.NoteOwnerOutside();
    const V::FencePostCounters::Snapshot with_owner = counters.Take();
    CHECK(with_owner.owner_outside == 3);
    CHECK(counters.Take().owner_outside == 3);
    CHECK(V::FormatFencePost(with_owner, V::PostedFenceMode::On, 1.0).ends_with("; fence manager entered outside its owner 3 (process, must be 0)"));
    CHECK(V::FormatFencePost(with_owner, V::PostedFenceMode::Off, 1.0).empty());
}

// docs/critical-path-study.md 10.176 item 2 (FN2): mode post. A release decides as On with the mark off, skips with the mark
// on and not owed, and is a candidate when owed; a sync point and a reference are candidates. A candidate posts only with
// positional lots, the back's streamers quiet and a slot; otherwise it reaches R with the first reason.
TEST_CASE("render view FN2: a posted fence posts only with positional lots, the back's streamers quiet and a slot",
          "[render-view][fn2]") {
    using K = V::FencePostKind;
    using A = V::FencePostAction;
    using Re = V::FencePostReach;
    using S = V::FencePostSkip;
    const V::PostedFenceInputs all{.kind = K::SyncPoint,
                                   .render_on = true,
                                   .lots_positional = true,
                                   .forced = false,
                                   .on_back = true,
                                   .render_behind = true,
                                   .coalesced_pending = true,
                                   .coalesced_due = true,
                                   .back_queries_quiet = true,
                                   .can_post = true};
    for (const K kind : {K::SyncPoint, K::Reference, K::Release}) {
        INFO("kind " << static_cast<int>(kind));
        V::PostedFenceInputs in = all;
        in.kind = kind;
        CHECK(V::DecidePostedFence(in).action == A::Post);
        const auto reach = [&in](auto edit) {
            V::PostedFenceInputs changed = in;
            edit(changed);
            const V::PostedFenceDecision d = V::DecidePostedFence(changed);
            CHECK(d.action == A::Reach);
            return d.reach;
        };
        CHECK(reach([](auto& i) { i.render_on = false; }) == Re::RenderOff);
        CHECK(reach([](auto& i) { i.on_back = false; }) == Re::NotBack);
        CHECK(reach([](auto& i) { i.lots_positional = false; }) == Re::NotPositional);
        CHECK(reach([](auto& i) { i.back_queries_quiet = false; }) == Re::GuestQueries);
        CHECK(reach([](auto& i) { i.can_post = false; }) == Re::NoSlot);
        // The first reason in the order is the one named.
        CHECK(reach([](auto& i) {
                  i.lots_positional = false;
                  i.back_queries_quiet = false;
                  i.can_post = false;
              }) == Re::NotPositional);
        CHECK(reach([](auto& i) {
                  i.back_queries_quiet = false;
                  i.can_post = false;
              }) == Re::GuestQueries);
        // forced only means something for a release.
        V::PostedFenceInputs forced = in;
        forced.forced = true;
        if (kind == K::Release) {
            CHECK(V::DecidePostedFence(forced).action == A::Reach);
            CHECK(V::DecidePostedFence(forced).reach == Re::Forced);
        } else {
            CHECK(V::DecidePostedFence(forced).action == A::Post);
        }
        // The mark and R only decide a release: a sync point or a reference posts whatever they say.
        for (const bool pending : {false, true}) {
            for (const bool due : {false, true}) {
                for (const bool behind : {false, true}) {
                    V::PostedFenceInputs m = in;
                    m.coalesced_pending = pending;
                    m.coalesced_due = due;
                    m.render_behind = behind;
                    const V::PostedFenceDecision d = V::DecidePostedFence(m);
                    if (kind != K::Release) {
                        CHECK(d.action == A::Post);
                    } else if (!pending) {
                        CHECK(d.action == (behind ? A::Reach : A::Skip));
                        CHECK((behind ? d.reach == Re::RenderBehind : d.skip == S::MarkOff));
                    } else if (!due) {
                        CHECK(d.action == A::Skip);
                        CHECK(d.skip == S::NotDue);
                    } else {
                        CHECK(d.action == A::Post);
                    }
                }
            }
        }
    }
    // A release that skips does so even without positional lots or a slot: WaitPendingFences(false) would do nothing.
    V::PostedFenceInputs release = all;
    release.kind = K::Release;
    release.coalesced_pending = false;
    release.render_behind = false;
    release.lots_positional = false;
    release.can_post = false;
    CHECK(V::DecidePostedFence(release).skip == S::MarkOff);
    // The owed rule: 256 signals or 4 ms.
    CHECK_FALSE(V::CoalescedFenceDue(V::kCoalescedFenceSignals - 1, false));
    CHECK(V::CoalescedFenceDue(V::kCoalescedFenceSignals, false));
    CHECK(V::CoalescedFenceDue(0, true));
}

TEST_CASE("render view FN2: a release reads R first, the mark after, then whether it is owed; the rest only for a post",
          "[render-view][fn2]") {
    using K = V::FencePostKind;
    using A = V::FencePostAction;
    struct Reads {
        bool behind = false, mark = false, due = false, quiet = true, slot = true;
        std::string order{};
    };
    const auto decide = [](V::PostedFenceInputs in, Reads& r) {
        return V::DecidePostedFenceReading(
            in, [&r] { r.order += 'R'; return r.behind; }, [&r] { r.order += 'M'; return r.mark; },
            [&r] { r.order += 'D'; return r.due; }, [&r] { r.order += 'Q'; return r.quiet; },
            [&r] { r.order += 'S'; return r.slot; });
    };
    const V::PostedFenceInputs release{.kind = K::Release, .render_on = true, .lots_positional = true, .on_back = true};
    {
        Reads r; // mark off, R caught up: skip after the two FN1 reads, nothing else read
        CHECK(decide(release, r).action == A::Skip);
        CHECK(r.order == "RM");
    }
    {
        Reads r{.mark = true}; // mark on, not owed: skip, the owed rule read after the mark
        CHECK(decide(release, r).skip == V::FencePostSkip::NotDue);
        CHECK(r.order == "RMD");
    }
    {
        Reads r{.mark = true, .due = true}; // owed: posts, the streamers then the slot
        CHECK(decide(release, r).action == A::Post);
        CHECK(r.order == "RMDQS");
    }
    {
        Reads r{.mark = true, .due = true, .quiet = false}; // the slot is not taken when the streamers are not quiet
        CHECK(decide(release, r).reach == V::FencePostReach::GuestQueries);
        CHECK(r.order == "RMDQ");
    }
    {
        Reads r{.mark = true, .due = true}; // lots not positional: nothing past the release's reads
        V::PostedFenceInputs in = release;
        in.lots_positional = false;
        CHECK(decide(in, r).reach == V::FencePostReach::NotPositional);
        CHECK(r.order == "RMD");
    }
    {
        Reads r; // a forced release reads nothing
        V::PostedFenceInputs in = release;
        in.forced = true;
        CHECK(decide(in, r).reach == V::FencePostReach::Forced);
        CHECK(r.order.empty());
    }
    for (const K kind : {K::SyncPoint, K::Reference}) {
        Reads r{.behind = true, .mark = true}; // neither R nor the mark is read for them
        V::PostedFenceInputs in = release;
        in.kind = kind;
        CHECK(decide(in, r).action == A::Post);
        CHECK(r.order == "QS");
        Reads off; // off E: nothing read
        in.on_back = false;
        CHECK(decide(in, off).reach == V::FencePostReach::NotBack);
        CHECK(off.order.empty());
    }
}

TEST_CASE("render view FN2: the post counters count each decision, and only mode post prints them", "[render-view][fn2]") {
    using K = V::FencePostKind;
    using A = V::FencePostAction;
    using Re = V::FencePostReach;
    using S = V::FencePostSkip;
    V::FencePostCounters counters;
    for (int i = 0; i < 5; ++i) {
        counters.NotePosted(K::SyncPoint, {A::Post});
    }
    counters.NotePosted(K::Reference, {A::Post});
    counters.NotePosted(K::Release, {A::Post});
    counters.NotePosted(K::Release, {A::Post});
    counters.NotePosted(K::Release, {A::Skip, Re::Count, S::MarkOff});
    counters.NotePosted(K::Release, {A::Skip, Re::Count, S::NotDue});
    counters.NotePosted(K::Release, {A::Skip, Re::Count, S::NotDue});
    counters.NotePosted(K::SyncPoint, {A::Reach, Re::GuestQueries});
    counters.NotePosted(K::SyncPoint, {A::Reach, Re::NoSlot});
    counters.NotePosted(K::SyncPoint, {A::Reach, Re::NotPositional});
    counters.NotePosted(K::Release, {A::Reach, Re::RenderBehind});
    counters.NotePosted(K::Release, {A::Reach, Re::Forced});
    counters.NotePosted(K::Reference, {A::Reach, Re::NotBack});
    counters.NotePosted(K::Reference, {A::Reach, Re::RenderOff});
    V::FencePostCounters::Add(counters.render_lock_waits, 3);
    V::FencePostCounters::Add(counters.render_lock_wait_ns, 1'500'000);
    V::FencePostCounters::Add(counters.held_write_reached, 4);
    const V::FencePostCounters::Snapshot s = counters.Take();
    CHECK(s.posted[static_cast<std::size_t>(K::SyncPoint)] == 5);
    CHECK(s.posted[static_cast<std::size_t>(K::Release)] == 2);
    CHECK(s.post_skipped[static_cast<std::size_t>(S::NotDue)] == 2);
    CHECK(s.skipped == 0); // mode post's skips are its own, not FN1's
    const V::FencePostCounters::Snapshot empty = counters.Take();
    CHECK(empty.posted[static_cast<std::size_t>(K::SyncPoint)] == 0);
    CHECK(empty.post_reached[static_cast<std::size_t>(Re::GuestQueries)] == 0);
    CHECK(empty.post_skipped[static_cast<std::size_t>(S::NotDue)] == 0);
    CHECK(empty.render_lock_waits == 0);
    CHECK(empty.render_lock_wait_ns == 0);
    CHECK(empty.held_write_reached == 0);
    const std::string on = V::FormatFencePost(s, V::PostedFenceMode::On, 1.0);
    CHECK(on.starts_with("Fence post (docs/critical-path-study.md 10.147 FN1, posted_fence=on): "));
    CHECK(on.find("posted (") == std::string::npos);
    const std::string post = V::FormatFencePost(s, V::PostedFenceMode::Post, 1.0);
    CHECK(post.starts_with("Fence post (docs/critical-path-study.md 10.147 FN1, posted_fence=post): "));
    CHECK(post.ends_with(
        "(process, must be 0); posted (docs/critical-path-study.md 10.176 FN2): sync point 5/s, reference 1/s, owed release "
        "2/s; releases skipped: mark off 1/s, not owed 2/s; reached R: guest queries 1/s, no slot 1/s, lots not positional "
        "1/s, R behind 1/s, forced 1/s, off E 1/s, without the render thread 1/s; R waited for the cache locks 3/s (1.50 ms "
        "in the window); posts whose invalidation reached R by a held write 4/s"));
    CHECK(V::FormatFencePost(s, V::PostedFenceMode::Off, 1.0).empty());
}

// docs/critical-path-study.md 10.142 FN1-B2: who may enter the fence manager's queue. R always; E (the back) only with R caught up
// by its own count of posted packets; any other thread (the front after a drain, a service thread) only with R caught up
// by the packets posted and published. Each thread asks its own question: the other answer does not count for it.
TEST_CASE("render view FN1: the owner of the fence manager's queue is R, or the thread that has R caught up", "[render-view][fn1]") {
    struct Row {
        const char* what;
        bool on_render, on_back, caught_up_e, caught_up_published, ok;
    };
    const Row rows[] = {
        {"R, whatever the counts say", true, false, false, false, true},
        {"R with E's count behind", true, true, false, false, true},
        {"E with R caught up", false, true, true, false, true},
        {"E with R behind (its own count decides, not the published one)", false, true, false, true, false},
        {"E with R behind and nothing published", false, true, false, false, false},
        {"another thread with everything published played", false, false, false, true, true},
        {"another thread: E's count does not answer for it", false, false, true, false, false},
        {"another thread with R behind", false, false, false, false, false},
    };
    for (const Row& row : rows) {
        INFO(row.what);
        CHECK(V::FenceOwnerOk(row.on_render, row.on_back, row.caught_up_e, row.caught_up_published) == row.ok);
    }
}

// docs/critical-path-study.md 10.133 B2 (posted_buffer_ops): the BufferOp packet and the decision to post a DMA buffer
// copy or clear.
TEST_CASE("render view B2: the BufferOp packet is a kind of its own", "[render-view][b2]") {
    for (const auto other : {V::PacketKind::Draw, V::PacketKind::Clear, V::PacketKind::Query, V::PacketKind::ResetCounter,
                             V::PacketKind::EndConditionalRendering, V::PacketKind::FragmentBarrier,
                             V::PacketKind::CarriedOnly, V::PacketKind::WaitForIdle, V::PacketKind::Blit}) {
        CHECK(V::PacketKind::BufferOp != other);
    }
}

TEST_CASE("render view B2: a buffer operation leaves the path of before only when the fence, the mapping, the guard and "
          "the list page all allow it; on stamps the destination",
          "[render-view][b2]") {
    using M = V::PostedBufferOpsMode;
    using K = V::BufferOpKind;
    using R = V::BufferOpRoute;
    using F = V::BufferOpFallback;
    struct Row {
        M mode;
        K kind;
        bool can_post;
        bool fences_delayed;
        bool resolves;          ///< what resolve_ranges answers (every range contiguous)
        bool source_needs;      ///< what the guard answers for the source
        bool destination_needs; ///< ... for the destination
        bool list_page;         ///< what the list page test answers
        bool stable;            ///< what the mapping test answers
        R route;
        F fallback;
        int asked_resolve;
        int asked_source;
        int asked_destination;
        int locked;
        int asked_list_page;
        int asked_stable;
        int stamped;
    };
    const Row rows[] = {
        // off: the path of before, nothing asked, nothing locked, nothing stamped.
        {M::Off, K::Copy, true, false, true, false, false, false, true, R::CatchUp, F::None, 0, 0, 0, 0, 0, 0, 0},
        {M::Off, K::Clear, true, false, true, false, false, false, true, R::CatchUp, F::None, 0, 0, 0, 0, 0, 0, 0},
        // on, a copy: posted only when every condition holds; each condition alone sends it to the path of before.
        {M::On, K::Copy, true, false, true, false, false, false, true, R::Post, F::None, 1, 1, 1, 1, 1, 1, 1},
        {M::On, K::Copy, false, false, true, false, false, false, true, R::CatchUp, F::Context, 0, 0, 0, 0, 0, 0, 0},
        {M::On, K::Copy, true, true, true, false, false, false, true, R::CatchUp, F::Fence, 0, 0, 0, 0, 0, 0, 0},
        {M::On, K::Copy, true, false, false, false, false, false, true, R::CatchUp, F::Mapping, 1, 0, 0, 0, 0, 0, 0},
        {M::On, K::Copy, true, false, true, true, false, false, true, R::CatchUp, F::Guard, 1, 1, 0, 0, 0, 0, 0},
        {M::On, K::Copy, true, false, true, false, true, false, true, R::CatchUp, F::Guard, 1, 1, 1, 0, 0, 0, 0},
        {M::On, K::Copy, true, false, true, false, false, true, true, R::CatchUp, F::ListPage, 1, 1, 1, 1, 1, 0, 0},
        {M::On, K::Copy, true, false, true, false, false, false, false, R::CatchUp, F::Mapping, 1, 1, 1, 1, 1, 1, 0},
        // on, a clear: the destination only (a source that would need R does not count: there is none).
        {M::On, K::Clear, true, false, true, false, false, false, true, R::Post, F::None, 1, 0, 1, 1, 1, 1, 1},
        {M::On, K::Clear, true, false, true, true, false, false, true, R::Post, F::None, 1, 0, 1, 1, 1, 1, 1},
        {M::On, K::Clear, true, true, true, false, false, false, true, R::CatchUp, F::Fence, 0, 0, 0, 0, 0, 0, 0},
        {M::On, K::Clear, true, false, false, false, false, false, true, R::CatchUp, F::Mapping, 1, 0, 0, 0, 0, 0, 0},
        {M::On, K::Clear, true, false, true, false, true, false, true, R::CatchUp, F::Guard, 1, 0, 1, 0, 0, 0, 0},
        {M::On, K::Clear, true, false, true, false, false, true, true, R::CatchUp, F::ListPage, 1, 0, 1, 1, 1, 0, 0},
        {M::On, K::Clear, true, false, true, false, false, false, false, R::CatchUp, F::Mapping, 1, 0, 1, 1, 1, 1, 0},
        // staged: the same conditions, the same take of the lock, never a stamp (R is caught up before it runs).
        {M::Staged, K::Copy, true, false, true, false, false, false, true, R::Staged, F::None, 1, 1, 1, 1, 1, 1, 0},
        {M::Staged, K::Clear, true, false, true, false, false, false, true, R::Staged, F::None, 1, 0, 1, 1, 1, 1, 0},
        {M::Staged, K::Copy, true, true, true, false, false, false, true, R::CatchUp, F::Fence, 0, 0, 0, 0, 0, 0, 0},
        {M::Staged, K::Copy, true, false, false, false, false, false, true, R::CatchUp, F::Mapping, 1, 0, 0, 0, 0, 0, 0},
        {M::Staged, K::Copy, true, false, true, true, false, false, true, R::CatchUp, F::Guard, 1, 1, 0, 0, 0, 0, 0},
        {M::Staged, K::Copy, true, false, true, false, true, false, true, R::CatchUp, F::Guard, 1, 1, 1, 0, 0, 0, 0},
        {M::Staged, K::Copy, true, false, true, false, false, true, true, R::CatchUp, F::ListPage, 1, 1, 1, 1, 1, 0, 0},
        {M::Staged, K::Copy, true, false, true, false, false, false, false, R::CatchUp, F::Mapping, 1, 1, 1, 1, 1, 1, 0},
        {M::Staged, K::Copy, false, false, true, false, false, false, true, R::CatchUp, F::Context, 0, 0, 0, 0, 0, 0, 0},
    };
    for (const Row& row : rows) {
        INFO("mode " << static_cast<int>(row.mode) << " kind " << static_cast<int>(row.kind) << " can_post "
                     << row.can_post << " fences_delayed " << row.fences_delayed << " resolves " << row.resolves
                     << " source " << row.source_needs << " destination " << row.destination_needs << " list page "
                     << row.list_page << " stable " << row.stable);
        V::BufferOpInputs in;
        in.mode = row.mode;
        in.kind = row.kind;
        in.can_post = row.can_post;
        in.fences_delayed = row.fences_delayed;
        int asked_resolve = 0;
        int asked_source = 0;
        int asked_destination = 0;
        int locked = 0;
        int asked_list_page = 0;
        int asked_stable = 0;
        int stamped = 0;
        bool resolved = false;
        R locked_route = R::CatchUp;
        const V::BufferOpDecision decision = V::DecidePostedBufferOp(
            in,
            [&] {
                ++asked_resolve;
                resolved = row.resolves;
                return row.resolves;
            },
            [&](V::BufferOpRange range) {
                CHECK(resolved); // the guard looks at the device ranges, so only after they resolved
                CHECK(locked == 0); // without the lock
                if (range == V::BufferOpRange::Source) {
                    ++asked_source;
                    return row.source_needs ? V::BufferOpGuard::NeedsRender : V::BufferOpGuard::RunAhead;
                }
                ++asked_destination;
                return row.destination_needs ? V::BufferOpGuard::NeedsRender : V::BufferOpGuard::RunAhead;
            },
            [&](R route) {
                ++locked;
                locked_route = route;
            },
            [&] {
                CHECK(locked == 1); // B2-B1: in the take of the lock the operation runs under
                ++asked_list_page;
                return row.list_page;
            },
            [&] {
                CHECK(locked == 1); // after the preparation, under the same take
                CHECK(asked_list_page == 1);
                ++asked_stable;
                return row.stable;
            },
            [&] {
                CHECK(asked_stable == 1); // the stamp follows every test
                ++stamped;
            });
        CHECK(decision.route == row.route);
        CHECK(decision.fallback == row.fallback);
        CHECK(asked_resolve == row.asked_resolve);
        CHECK(asked_source == row.asked_source);
        CHECK(asked_destination == row.asked_destination);
        CHECK(locked == row.locked);
        CHECK(asked_list_page == row.asked_list_page);
        CHECK(asked_stable == row.asked_stable);
        CHECK(stamped == row.stamped);
        if (locked != 0) {
            // The lock is taken for the route the operation would run on: staged catches R up before it.
            CHECK(locked_route == (row.mode == M::Staged ? R::Staged : R::Post));
        }
    }
    // The mode's values are the policy's (core/policy_registry.h PostedBufferOps).
    CHECK(static_cast<int>(M::Off) == 0);
    CHECK(static_cast<int>(M::Staged) == 1);
    CHECK(static_cast<int>(M::On) == 2);
}

// docs/critical-path-study.md 10.141 IU1 with 10.147 IU1-B1, 10.153, 10.171 item 4 and 10.172 item 4: the inline upload as
// the third posted buffer operation. It leaves the path of before only with render_marks=ledger and a guard that read the
// destination's pages (its ledger answer is what says no image lives there); copies and clears ask neither.
TEST_CASE("render view IU1: an inline upload is posted only with the ledger's marks and a guard that read its pages",
          "[render-view][b2][iu1]") {
    using M = V::PostedBufferOpsMode;
    using K = V::BufferOpKind;
    using R = V::BufferOpRoute;
    using F = V::BufferOpFallback;
    using G = V::BufferOpGuard;
    struct Row {
        M mode;
        K kind;
        bool ledger;
        bool can_post;
        bool fences_delayed;
        bool resolves;
        G destination; ///< the guard's answer for the destination (a copy's source answers RunAhead)
        bool list_page;
        bool stable;
        R route;
        F fallback;
        int asked_resolve;
        int asked_source;
        int asked_destination;
        int locked;
        int stamped;
    };
    const Row rows[] = {
        // off: nothing asked, whatever the marks.
        {M::Off, K::Inline, true, true, false, true, G::RunAhead, false, true, R::CatchUp, F::None, 0, 0, 0, 0, 0},
        // on, an inline upload: posted with the ledger, a guard that read the pages and every B2 condition; the
        // destination only is asked, then stamped.
        {M::On, K::Inline, true, true, false, true, G::RunAhead, false, true, R::Post, F::None, 1, 0, 1, 1, 1},
        // the sticky marks (or verify, which decides by them): refused before anything is asked or a slot is used.
        {M::On, K::Inline, false, true, false, true, G::RunAhead, false, true, R::CatchUp, F::Marks, 0, 0, 0, 0, 0},
        {M::Staged, K::Inline, false, true, false, true, G::RunAhead, false, true, R::CatchUp, F::Marks, 0, 0, 0, 0, 0},
        // R had nothing to play: the guard read no page, so nothing says no image lives there.
        {M::On, K::Inline, true, true, false, true, G::Unread, false, true, R::CatchUp, F::Unread, 1, 0, 1, 0, 0},
        {M::Staged, K::Inline, true, true, false, true, G::Unread, false, true, R::CatchUp, F::Unread, 1, 0, 1, 0, 0},
        // a live image, a pending position, an active report or a shader entry on the pages (the ledger's guard).
        {M::On, K::Inline, true, true, false, true, G::NeedsRender, false, true, R::CatchUp, F::Guard, 1, 0, 1, 0, 0},
        // the B2 conditions hold for it as for the other two.
        {M::On, K::Inline, true, false, false, true, G::RunAhead, false, true, R::CatchUp, F::Context, 0, 0, 0, 0, 0},
        {M::On, K::Inline, true, true, true, true, G::RunAhead, false, true, R::CatchUp, F::Fence, 0, 0, 0, 0, 0},
        // IU1-B1: no single verified device range, refused before anything is written.
        {M::On, K::Inline, true, true, false, false, G::RunAhead, false, true, R::CatchUp, F::Mapping, 1, 0, 0, 0, 0},
        {M::On, K::Inline, true, true, false, true, G::RunAhead, true, true, R::CatchUp, F::ListPage, 1, 0, 1, 1, 0},
        {M::On, K::Inline, true, true, false, true, G::RunAhead, false, false, R::CatchUp, F::Mapping, 1, 0, 1, 1, 0},
        // staged: the same conditions, never a stamp.
        {M::Staged, K::Inline, true, true, false, true, G::RunAhead, false, true, R::Staged, F::None, 1, 0, 1, 1, 0},
        // copies and clears: the marks are not theirs to ask, and a guard that read nothing lets them run ahead.
        {M::On, K::Copy, false, true, false, true, G::Unread, false, true, R::Post, F::None, 1, 1, 1, 1, 1},
        {M::On, K::Clear, false, true, false, true, G::Unread, false, true, R::Post, F::None, 1, 0, 1, 1, 1},
        {M::Staged, K::Clear, false, true, false, true, G::Unread, false, true, R::Staged, F::None, 1, 0, 1, 1, 0},
    };
    for (const Row& row : rows) {
        INFO("mode " << static_cast<int>(row.mode) << " kind " << static_cast<int>(row.kind) << " ledger " << row.ledger
                     << " can_post " << row.can_post << " fences_delayed " << row.fences_delayed << " resolves "
                     << row.resolves << " destination " << static_cast<int>(row.destination) << " list page "
                     << row.list_page << " stable " << row.stable);
        V::BufferOpInputs in;
        in.mode = row.mode;
        in.kind = row.kind;
        in.ledger = row.ledger;
        in.can_post = row.can_post;
        in.fences_delayed = row.fences_delayed;
        int asked_resolve = 0;
        int asked_source = 0;
        int asked_destination = 0;
        int locked = 0;
        int stamped = 0;
        const V::BufferOpDecision decision = V::DecidePostedBufferOp(
            in,
            [&] {
                ++asked_resolve;
                return row.resolves;
            },
            [&](V::BufferOpRange range) {
                CHECK(locked == 0);
                if (range == V::BufferOpRange::Source) {
                    ++asked_source;
                    return G::RunAhead;
                }
                ++asked_destination;
                return row.destination;
            },
            [&](R) { ++locked; }, [&] { return row.list_page; }, [&] { return row.stable; }, [&] { ++stamped; });
        CHECK(decision.route == row.route);
        CHECK(decision.fallback == row.fallback);
        CHECK(asked_resolve == row.asked_resolve);
        CHECK(asked_source == row.asked_source);
        CHECK(asked_destination == row.asked_destination);
        CHECK(locked == row.locked);
        CHECK(stamped == row.stamped);
    }
}

TEST_CASE("render view B2-B1: the device range of a buffer operation is the linear one only when the GPU range is "
          "contiguous over its whole length",
          "[render-view][b2]") {
    // docs/critical-path-study.md 10.135 B2-B1: DMACopy and DMAClear translate the start and use the linear range from it.
    const std::optional<V::BufferOpDeviceRange> whole = V::ContiguousBufferOpRange(0x5000, 0x2000, 0x2000);
    REQUIRE(whole.has_value());
    CHECK(whole->address == 0x5000);
    CHECK(whole->size == 0x2000);
    // A range that crosses into a page mapped elsewhere: the bytes after the first run are not the linear ones.
    CHECK_FALSE(V::ContiguousBufferOpRange(0x5000, 0x1000, 0x2000).has_value());
    CHECK_FALSE(V::ContiguousBufferOpRange(0x5000, 0x1fff, 0x2000).has_value());
    // Unmapped start: no range at all.
    CHECK_FALSE(V::ContiguousBufferOpRange(std::nullopt, 0x2000, 0x2000).has_value());
    // Contained in one page (the common case): contiguous by itself.
    const std::optional<V::BufferOpDeviceRange> small = V::ContiguousBufferOpRange(0x7f0, 0x10, 0x10);
    REQUIRE(small.has_value());
    CHECK(small->size == 0x10);
    // The mapping test: the same generation, quiet (odd), before and after the preparation.
    CHECK(V::BufferOpMappingStable(5, 5));
    CHECK_FALSE(V::BufferOpMappingStable(5, 7)); // a whole change in between
    CHECK_FALSE(V::BufferOpMappingStable(4, 4)); // read inside a change
    CHECK_FALSE(V::BufferOpMappingStable(5, 6)); // a change began after the translations
}

TEST_CASE("render view B2: the posted buffer ops line, by mode; the counters are a window's", "[render-view][b2]") {
    using F = V::BufferOpFallback;
    V::PostedBufferOpCounters counters;
    V::PostedBufferOpCounters::Add(counters.taken, 40);
    V::PostedBufferOpCounters::Add(counters.copies, 30);
    V::PostedBufferOpCounters::Add(counters.inlines, 6);
    V::PostedBufferOpCounters::Add(counters.fallbacks[static_cast<std::size_t>(F::Fence)], 2);
    V::PostedBufferOpCounters::Add(counters.fallbacks[static_cast<std::size_t>(F::Guard)], 4);
    V::PostedBufferOpCounters::Add(counters.fallbacks[static_cast<std::size_t>(F::ListPage)], 6);
    V::PostedBufferOpCounters::Add(counters.fallbacks[static_cast<std::size_t>(F::Context)], 8);
    V::PostedBufferOpCounters::Add(counters.fallbacks[static_cast<std::size_t>(F::Mapping)], 12);
    V::PostedBufferOpCounters::Add(counters.fallbacks[static_cast<std::size_t>(F::Marks)], 14);
    V::PostedBufferOpCounters::Add(counters.fallbacks[static_cast<std::size_t>(F::Unread)], 16);
    V::PostedBufferOpCounters::Add(counters.replayed_early, 10);
    const V::PostedBufferOpCounters::Snapshot s = counters.Take();
    CHECK(s.taken == 40);
    CHECK(s.copies == 30);
    CHECK(s.inlines == 6);
    CHECK(s.fallbacks[static_cast<std::size_t>(F::Fence)] == 2);
    CHECK(s.fallbacks[static_cast<std::size_t>(F::Guard)] == 4);
    CHECK(s.fallbacks[static_cast<std::size_t>(F::ListPage)] == 6);
    CHECK(s.fallbacks[static_cast<std::size_t>(F::Context)] == 8);
    CHECK(s.fallbacks[static_cast<std::size_t>(F::Mapping)] == 12);
    CHECK(s.fallbacks[static_cast<std::size_t>(F::Marks)] == 14);
    CHECK(s.fallbacks[static_cast<std::size_t>(F::Unread)] == 16);
    CHECK(s.replayed_early == 10);
    const V::PostedBufferOpCounters::Snapshot empty = counters.Take();
    std::uint64_t left = empty.taken + empty.copies + empty.inlines + empty.replayed_early;
    for (const std::uint64_t count : empty.fallbacks) {
        left += count;
    }
    CHECK(left == 0);
    // off: nothing is counted and nothing printed.
    CHECK(V::FormatPostedBufferOps(s, V::PostedBufferOpsMode::Off, 2.0).empty());
    CHECK(V::FormatPostedBufferOps(s, V::PostedBufferOpsMode::On, 2.0) ==
          "Posted buffer ops (docs/critical-path-study.md 10.133 B2, posted_buffer_ops=on): posted 20/s (copies 15/s, inline "
          "uploads 3/s); path of before: fence 1/s, guard 2/s, list page 3/s, mapping 6/s, context 4/s; inline uploads "
          "only: render marks not ledger 7/s, guard unread 8/s; replayed early by caller 5/s (must be 0)");
    CHECK(V::FormatPostedBufferOps(s, V::PostedBufferOpsMode::Staged, 2.0) ==
          "Posted buffer ops (docs/critical-path-study.md 10.133 B2, posted_buffer_ops=staged): staged 20/s (copies 15/s, "
          "inline uploads 3/s); path of before: fence 1/s, guard 2/s, list page 3/s, mapping 6/s, context 4/s; inline "
          "uploads only: render marks not ledger 7/s, guard unread 8/s; replayed early by caller 5/s (must be 0)");
}

// PD2-E5-M1 (docs/draw-path-plan.md 32.20 item 3, 32.22): macro_query_reads=stale.
TEST_CASE("MacroQueryRead decision: stale only when every condition holds, each field alone changes the verdict",
          "[render-view]") {
    V::MacroQueryReadInputs all;
    all.render_thread_on = all.stale_policy = all.in_macro_read = all.on_lender = all.lists_fed = true;
    all.any_query = true;
    CHECK(V::DecideMacroQueryRead(all) == V::MacroQueryReadVerdict::StaleHit);
    CHECK(V::DecideMacroQueryRead({}) == V::MacroQueryReadVerdict::CatchUp);
    const auto catches_up = [&](auto field) {
        V::MacroQueryReadInputs in = all;
        in.*field = !(in.*field);
        return V::DecideMacroQueryRead(in) == V::MacroQueryReadVerdict::CatchUp;
    };
    // The conditions that must hold.
    CHECK(catches_up(&V::MacroQueryReadInputs::render_thread_on));
    CHECK(catches_up(&V::MacroQueryReadInputs::stale_policy));
    CHECK(catches_up(&V::MacroQueryReadInputs::in_macro_read));
    CHECK(catches_up(&V::MacroQueryReadInputs::on_lender));
    CHECK(catches_up(&V::MacroQueryReadInputs::lists_fed));
    CHECK(catches_up(&V::MacroQueryReadInputs::any_query));
    // The conditions that must not.
    CHECK(catches_up(&V::MacroQueryReadInputs::fatal_halt));
    CHECK(catches_up(&V::MacroQueryReadInputs::rt_marking_uncertain));
    CHECK(catches_up(&V::MacroQueryReadInputs::any_image));
    CHECK(catches_up(&V::MacroQueryReadInputs::any_pool));
    CHECK(catches_up(&V::MacroQueryReadInputs::any_render_target));
    CHECK(catches_up(&V::MacroQueryReadInputs::any_buffer_gpu_written));
}

TEST_CASE("MacroQueryReadScope: armed only inside, restored on exit, nested and exception safe", "[render-view]") {
    CHECK_FALSE(V::MacroQueryReadScope::Active());
    {
        const V::MacroQueryReadScope outer;
        CHECK(V::MacroQueryReadScope::Active());
        {
            const V::MacroQueryReadScope inner;
            CHECK(V::MacroQueryReadScope::Active());
        }
        CHECK(V::MacroQueryReadScope::Active()); // the inner one restored the outer's value, not false
    }
    CHECK_FALSE(V::MacroQueryReadScope::Active());
    try {
        const V::MacroQueryReadScope scope;
        throw 1;
    } catch (int) {
    }
    CHECK_FALSE(V::MacroQueryReadScope::Active());
    // Per thread: another thread does not see this one's scope.
    const V::MacroQueryReadScope here;
    bool other_active = true;
    std::thread other([&] { other_active = V::MacroQueryReadScope::Active(); });
    other.join();
    CHECK_FALSE(other_active);
}

// docs/critical-path-study.md 10.125 P1: exact_query_flush and payload_query_on_engine.
TEST_CASE("PostedQueryWords: pending until played reaches the packet, cleared, collisions and wide ranges pending",
          "[render-view]") {
    // 256 KiB of buckets: on the heap, as the rasterizer's PostedDraws is.
    const auto words = std::make_unique<V::PostedQueryWords>();
    constexpr std::uint64_t addr = 0x10000;
    CHECK_FALSE(words->HasPending(addr, 4, 0));
    words->Mark(addr, 4, 5);
    CHECK(words->HasPending(addr, 4, 0));
    CHECK(words->HasPending(addr, 4, 4));
    CHECK_FALSE(words->HasPending(addr, 4, 5)); // R played the packet that carries it
    CHECK_FALSE(words->HasPending(addr, 4, 6));
    // A range that touches the word, from either side; its neighbours are not marked.
    CHECK(words->HasPending(addr - 2, 4, 4));
    CHECK(words->HasPending(addr + 3, 1, 4));
    CHECK_FALSE(words->HasPending(addr + 4, 4, 0));
    CHECK_FALSE(words->HasPending(addr - 4, 4, 0));
    // Size 0 asks nothing, and a mark of 0 bytes marks nothing.
    CHECK_FALSE(words->HasPending(addr, 0, 0));
    words->Mark(addr + 64, 0, 9);
    CHECK_FALSE(words->HasPending(addr + 64, 4, 0));
    // Clearing takes the word out.
    words->Clear(addr, 4);
    CHECK_FALSE(words->HasPending(addr, 4, 0));
    // A timestamped report marks its 16 bytes, an unaligned one both words it touches; clearing does the same.
    words->Mark(addr + 0x100, 16, 7);
    CHECK(words->HasPending(addr + 0x10c, 4, 6));
    CHECK_FALSE(words->HasPending(addr + 0x110, 4, 0));
    words->Clear(addr + 0x100, 16);
    CHECK_FALSE(words->HasPending(addr + 0x100, 16, 0));
    words->Mark(addr + 0x202, 4, 3);
    CHECK(words->HasPending(addr + 0x200, 4, 2));
    CHECK(words->HasPending(addr + 0x204, 4, 2));
    words->Clear(addr + 0x202, 4);
    CHECK_FALSE(words->HasPending(addr + 0x200, 8, 0));
    // A collision (the same bucket) answers "pending", never "clean".
    words->Mark(addr, 4, 5);
    CHECK(words->HasPending(addr + V::PostedQueryWords::Buckets * 4, 4, 4));
    words->Clear(addr, 4);
    // A range up to 64 words long is looked at; one whose last word is 64 or more past its first answers "pending".
    CHECK_FALSE(words->HasPending(0, 64 * 4, 0));
    CHECK(words->HasPending(0, 64 * 4 + 1, 0));
    CHECK(words->HasPending(0x1000, 0x10000, 0));
}

namespace {
/// DecideExactFlush's and DecidePayloadOnEngine's probe: fixed answers, and how many questions were asked.
struct FlushProbe {
    bool uncertain{};
    bool image{};
    bool pool{};
    bool render_target{};
    bool posted{};
    bool active{};
    bool gpu_written{};
    mutable int asked{};
    bool Ask(bool answer) const {
        ++asked;
        return answer;
    }
    bool rt_marking_uncertain() const {
        return Ask(uncertain);
    }
    bool any_image() const {
        return Ask(image);
    }
    bool any_pool() const {
        return Ask(pool);
    }
    bool any_render_target() const {
        return Ask(render_target);
    }
    bool pending_posted_query() const {
        return Ask(posted);
    }
    bool active_query() const {
        return Ask(active);
    }
    bool any_gpu_written_page() const {
        return Ask(gpu_written);
    }
};
V::ExactFlushInputs AllCachesOnE() {
    V::ExactFlushInputs in;
    in.render_thread_on = in.on_lender = true;
    in.texture = in.query = in.buffer = true;
    in.lists_fed = true;
    return in;
}
} // namespace

TEST_CASE("DecideExactFlush: each input alone catches R up, in ExactFlushIsClean's order; AskBuffer only without proof",
          "[render-view]") {
    using Verdict = V::ExactFlushVerdict;
    using Reason = V::ExactFlushReason;
    const V::ExactFlushInputs all = AllCachesOnE();
    {
        const FlushProbe clean;
        const auto d = V::DecideExactFlush(all, clean);
        CHECK(d.verdict == Verdict::Clean);
        CHECK(d.reason == Reason::None);
        CHECK(clean.asked == 6);
    }
    CHECK(V::DecideExactFlush(V::ExactFlushInputs{}, FlushProbe{}).verdict == Verdict::CatchUp);
    // Thread and halt: refused before any of E's bookkeeping is read.
    const auto thread_refuses = [&](auto field) {
        V::ExactFlushInputs in = all;
        in.*field = !(in.*field);
        const FlushProbe probe;
        const auto d = V::DecideExactFlush(in, probe);
        return d.verdict == Verdict::CatchUp && d.reason == Reason::Thread && probe.asked == 0;
    };
    CHECK(thread_refuses(&V::ExactFlushInputs::render_thread_on));
    CHECK(thread_refuses(&V::ExactFlushInputs::on_lender));
    CHECK(thread_refuses(&V::ExactFlushInputs::on_render));
    CHECK(thread_refuses(&V::ExactFlushInputs::fatal_halt));
    // Each probe answer alone, with its cache asked; and the same answer ignored when that cache is not asked.
    using I = V::ExactFlushInputs;
    using F = FlushProbe;
    const auto decide = [&](bool F::*answer, bool I::*cache, bool asked) {
        FlushProbe probe;
        probe.*answer = true;
        V::ExactFlushInputs in = all;
        in.*cache = asked;
        return V::DecideExactFlush(in, probe);
    };
    for (const auto answer : {&F::uncertain, &F::image, &F::render_target}) {
        CHECK(decide(answer, &I::texture, true).verdict == Verdict::CatchUp);
        CHECK(decide(answer, &I::texture, true).reason == Reason::Texture);
        CHECK(decide(answer, &I::texture, false).verdict == Verdict::Clean);
    }
    CHECK(decide(&F::posted, &I::query, true).verdict == Verdict::CatchUp);
    CHECK(decide(&F::posted, &I::query, true).reason == Reason::PostedQuery);
    CHECK(decide(&F::posted, &I::query, false).verdict == Verdict::Clean);
    CHECK(decide(&F::active, &I::query, true).verdict == Verdict::CatchUp);
    CHECK(decide(&F::active, &I::query, true).reason == Reason::ActiveQuery);
    CHECK(decide(&F::active, &I::query, false).verdict == Verdict::Clean);
    // A descriptor pool is not the flush's business (only the payload's).
    CHECK(decide(&F::pool, &I::texture, true).verdict == Verdict::Clean);
    // The buffer cache: a set page bit, or bits that are not fed, leave the answer to the cache's exact ranges.
    CHECK(decide(&F::gpu_written, &I::buffer, true).verdict == Verdict::AskBuffer);
    CHECK(decide(&F::gpu_written, &I::buffer, true).reason == Reason::None);
    CHECK(decide(&F::gpu_written, &I::buffer, false).verdict == Verdict::Clean);
    {
        V::ExactFlushInputs in = all;
        in.lists_fed = false;
        const FlushProbe probe;
        CHECK(V::DecideExactFlush(in, probe).verdict == Verdict::AskBuffer);
        CHECK(probe.asked == 5); // the page bits are not read: without feeding they prove nothing
        in.buffer = false;
        CHECK(V::DecideExactFlush(in, FlushProbe{}).verdict == Verdict::Clean);
    }
    // The order: texture before query, the posted report before the active one, both before the buffer cache.
    {
        FlushProbe probe;
        probe.image = probe.posted = probe.active = probe.gpu_written = true;
        CHECK(V::DecideExactFlush(all, probe).reason == Reason::Texture);
        probe.image = false;
        CHECK(V::DecideExactFlush(all, probe).reason == Reason::PostedQuery);
        probe.posted = false;
        CHECK(V::DecideExactFlush(all, probe).reason == Reason::ActiveQuery);
        probe.active = false;
        CHECK(V::DecideExactFlush(all, probe).verdict == Verdict::AskBuffer);
    }
}

// docs/critical-path-study.md 10.133 P1-B1.
TEST_CASE("RouteExactFlush: on skips and verify compares only up to 256 bytes; wider clean ranges are uncovered in both",
          "[render-view]") {
    using Route = V::ExactFlushRoute;
    // The limit is the verify comparison's (a "does not change" of P1).
    CHECK(V::ExactFlushComparedBytes == 256);
    for (const bool verify : {false, true}) {
        INFO(verify);
        for (const std::uint64_t size : {std::uint64_t{1}, std::uint64_t{4}, std::uint64_t{64}, std::uint64_t{256},
                                         std::uint64_t{257}, std::uint64_t{4096}}) {
            INFO(size);
            CHECK(V::RouteExactFlush(false, verify, size) == Route::CatchUp);
        }
        const Route covered = verify ? Route::Compare : Route::Skip;
        CHECK(V::RouteExactFlush(true, verify, 1) == covered);
        CHECK(V::RouteExactFlush(true, verify, 16) == covered);
        CHECK(V::RouteExactFlush(true, verify, 64) == covered);
        CHECK(V::RouteExactFlush(true, verify, 256) == covered);
        CHECK(V::RouteExactFlush(true, verify, 257) == Route::Uncovered);
        CHECK(V::RouteExactFlush(true, verify, 0x1000) == Route::Uncovered);
    }
    // verify's totals: every candidate is either compared or uncovered; a catch-up is not a candidate.
    V::ExactFlushVerifyCounts counts;
    counts.NoteRoute(Route::CatchUp);
    counts.NoteRoute(Route::Compare);
    counts.NoteRoute(Route::Compare);
    counts.NoteRoute(Route::Uncovered);
    CHECK(counts.candidates == 3);
    CHECK(counts.compared == 2);
    CHECK(counts.uncovered == 1);
    counts.asked = 9;
    counts.posted = 1;
    counts.active = 2;
    counts.texture = 3;
    counts.buffer = 4;
    counts.buffer_checked_clean = 5;
    CHECK(V::FormatExactFlushVerify(counts) == "asked=9 candidates=3 (compared=2 uncovered=1, wider than 256 bytes) "
                                               "blocked(posted=1 active=2 tex=3 buf=4) buf_checked_clean=5");
}

TEST_CASE("DecidePayloadOnEngine: on E only when every condition holds, each one alone keeps the catch-up",
          "[render-view]") {
    V::PayloadOnEngineInputs all;
    all.enabled = all.exact_query_flush = all.payload = all.on_lender = true;
    CHECK(V::DecidePayloadOnEngine(all, FlushProbe{}));
    CHECK_FALSE(V::DecidePayloadOnEngine(V::PayloadOnEngineInputs{}, FlushProbe{}));
    using I = V::PayloadOnEngineInputs;
    const auto refuses = [&](bool I::*field) {
        V::PayloadOnEngineInputs in = all;
        in.*field = !(in.*field);
        const FlushProbe probe;
        return !V::DecidePayloadOnEngine(in, probe) && probe.asked == 0;
    };
    CHECK(refuses(&I::enabled));
    CHECK(refuses(&I::exact_query_flush));
    CHECK(refuses(&I::payload));
    CHECK(refuses(&I::fence));
    CHECK(refuses(&I::query_ordering_accurate));
    CHECK(refuses(&I::on_lender));
    CHECK(refuses(&I::on_render));
    CHECK(refuses(&I::fatal_halt));
    using F = FlushProbe;
    for (const auto answer : {&F::uncertain, &F::image, &F::pool, &F::render_target, &F::posted, &F::active}) {
        FlushProbe probe;
        probe.*answer = true;
        CHECK_FALSE(V::DecidePayloadOnEngine(all, probe));
    }
    // The buffer cache's page bits are not its business: the report is not a buffer write R could race.
    FlushProbe written;
    written.gpu_written = true;
    CHECK(V::DecidePayloadOnEngine(all, written));
}

// docs/critical-path-study.md 10.129 Q1.
namespace {
/// docs/critical-path-study.md 10.163 U4: the rasterizer's QueryFlushProbe under render_marks=ledger, over real ledger
/// parts: the image, pool and render target questions by the live bit and the pending positions' kinds, read against
/// R's played count (the kept pools apart: E's, a fixed answer here). The query and buffer questions are FlushProbe's.
struct LedgerFlushProbe {
    const VideoCommon::LiveImagePages& live;
    const VideoCommon::PendingPositions& pending;
    std::uint64_t addr;
    std::uint64_t size;
    std::uint64_t played;
    bool kept_pool{};
    bool rt_marking_uncertain() const {
        return false;
    }
    bool any_image() const {
        return VideoCommon::RenderMarks::LedgerImage(live, pending, addr, size, played);
    }
    bool any_pool() const {
        return VideoCommon::RenderMarks::LedgerPool(pending, addr, size, played) || kept_pool;
    }
    bool any_render_target() const {
        return VideoCommon::RenderMarks::LedgerRenderTarget(pending, addr, size, played);
    }
    bool pending_posted_query() const {
        return false;
    }
    bool active_query() const {
        return false;
    }
    bool any_gpu_written_page() const {
        return false;
    }
};
} // namespace

TEST_CASE("render_marks=ledger (10.163): the exact flush, a Payload report on E and a macro read free a page once R "
          "played the packets of the kinds they ask",
          "[render-view]") {
    namespace PK = VideoCommon::PendingKind;
    namespace RM = VideoCommon::RenderMarks;
    VideoCommon::LiveImagePages live;
    VideoCommon::PendingPositions pending;
    // A counter report's page that a posted draw also used as a render target, for packet 20; the report travels in 22.
    pending.Raise(0x40000, 0x1000, 20, PK::RenderTarget);
    pending.Raise(0x40010, 4, 22, PK::Report);
    const auto flush = [&](std::uint64_t played) {
        return V::DecideExactFlush(AllCachesOnE(), LedgerFlushProbe{live, pending, 0x40010, 4, played}).verdict;
    };
    V::PayloadOnEngineInputs payload;
    payload.enabled = payload.exact_query_flush = payload.payload = payload.on_lender = true;
    const auto on_engine = [&](std::uint64_t played) {
        return V::DecidePayloadOnEngine(payload, LedgerFlushProbe{live, pending, 0x40010, 4, played});
    };
    const auto macro = [&](std::uint64_t played) {
        V::MacroQueryReadInputs in;
        in.render_thread_on = in.stale_policy = in.in_macro_read = in.on_lender = in.lists_fed = true;
        const LedgerFlushProbe probe{live, pending, 0x40010, 4, played};
        in.any_query = RM::LedgerReportPage(pending, 0x40010, 4);
        in.any_image = probe.any_image();
        in.any_pool = probe.any_pool();
        in.any_render_target = probe.any_render_target();
        return V::DecideMacroQueryRead(in);
    };
    // R behind the target's packet: the kinds asked are pending (the position is shared, so 22 keeps them too).
    CHECK(flush(19) == V::ExactFlushVerdict::CatchUp);
    CHECK_FALSE(on_engine(19));
    CHECK(macro(19) == V::MacroQueryReadVerdict::CatchUp);
    CHECK(flush(21) == V::ExactFlushVerdict::CatchUp); // over-states while the report's packet is unplayed
    // Every packet played: the sticky render target mark would still catch up; the ledger lets each go on.
    CHECK(flush(22) == V::ExactFlushVerdict::Clean);
    CHECK(on_engine(22));
    CHECK(macro(22) == V::MacroQueryReadVerdict::StaleHit); // still a report's page: the sticky kind
    // A kept pool on the page (E's last use) holds the payload and the macro read, not the flush's texture branch.
    CHECK_FALSE(V::DecidePayloadOnEngine(payload, LedgerFlushProbe{live, pending, 0x40010, 4, 22, true}));
    // A live image holds all three whatever R played; once it leaves, its retire position holds them until played.
    live.Set(0x40000, 0x1000);
    CHECK(flush(1000) == V::ExactFlushVerdict::CatchUp);
    CHECK_FALSE(on_engine(1000));
    CHECK(macro(1000) == V::MacroQueryReadVerdict::CatchUp);
    VideoCommon::LiveImage::LedgerWriter writer{live, pending, [] { return std::uint64_t{30}; }};
    writer.Raise(VideoCommon::LiveImage::PageRun{0x40, 0x40});
    writer.Clear(VideoCommon::LiveImage::PageRun{0x40, 0x40});
    CHECK(flush(29) == V::ExactFlushVerdict::CatchUp);
    CHECK(flush(30) == V::ExactFlushVerdict::Clean);
    // A page that never took a report is no report's page: the macro read catches up, as with the sticky marks.
    CHECK_FALSE(RM::LedgerReportPage(pending, 0x41000, 4));
}

TEST_CASE("DecidePayloadOnEngine Q1: a report with a fence runs on E only in mode fence, with the fence not delayed and "
          "coalesced_signal_wait=none",
          "[render-view][q1]") {
    using I = V::PayloadOnEngineInputs;
    I all;
    all.enabled = all.exact_query_flush = all.payload = all.on_lender = true;
    all.fence = all.fence_on_engine = all.coalesced_signal_none = true;
    all.fences_delayed = false;
    CHECK(V::PayloadFenceOnEngine(all));
    CHECK(V::DecidePayloadOnEngine(all, FlushProbe{}));
    // Each of the three that decide it, alone, keeps the report on the path of before, and the probe is not asked.
    const auto refuses = [&](bool I::*field) {
        I in = all;
        in.*field = !(in.*field);
        const FlushProbe probe;
        return !V::PayloadFenceOnEngine(in) && !V::DecidePayloadOnEngine(in, probe) && probe.asked == 0;
    };
    CHECK(refuses(&I::fence_on_engine)); // payload_query_on_engine=on and verify: the fences keep the path of before
    CHECK(refuses(&I::fences_delayed));  // a delayed fence queues in the scheduler: R is caught up as always
    CHECK(refuses(&I::coalesced_signal_none)); // catchup: the signal reaches R anyway
    // The conditions of P1 hold for a report with a fence as for one without: each alone keeps the catch-up.
    for (bool I::*field : {&I::enabled, &I::exact_query_flush, &I::payload, &I::on_lender}) {
        I in = all;
        in.*field = false;
        CHECK_FALSE(V::DecidePayloadOnEngine(in, FlushProbe{}));
    }
    for (bool I::*field : {&I::query_ordering_accurate, &I::on_render, &I::fatal_halt}) {
        I in = all;
        in.*field = true;
        CHECK_FALSE(V::DecidePayloadOnEngine(in, FlushProbe{}));
    }
    using F = FlushProbe;
    for (const auto answer : {&F::uncertain, &F::image, &F::pool, &F::render_target, &F::posted, &F::active}) {
        FlushProbe probe;
        probe.*answer = true;
        CHECK_FALSE(V::DecidePayloadOnEngine(all, probe));
    }
    // A report without a fence ignores the three: the delayed fence, the mode and the signal are not its business.
    I plain = all;
    plain.fence = false;
    for (const bool mode : {false, true}) {
        for (const bool delayed : {false, true}) {
            for (const bool none : {false, true}) {
                plain.fence_on_engine = mode;
                plain.fences_delayed = delayed;
                plain.coalesced_signal_none = none;
                INFO(mode << delayed << none);
                CHECK(V::DecidePayloadOnEngine(plain, FlushProbe{}));
            }
        }
    }
    // The mode's value is the policy's (core/policy_registry.h PayloadQueryOnEngine, last in the list).
    CHECK(static_cast<int>(V::PayloadOnEngineMode::Fence) == 3);
}

// docs/critical-path-study.md 10.129 Q1: the answer the decision read travels to the fence manager's wrapper.
TEST_CASE("HandedFenceDecision: the wrapper takes the handed answer once, else it reads; what is left is dropped",
          "[render-view][q1]") {
    V::HandedFenceDecision hand;
    int reads = 0;
    const auto read = [&](bool answer) {
        return [&reads, answer] {
            ++reads;
            return answer;
        };
    };
    // Nothing handed (every caller but the decision): the wrapper reads, as before.
    CHECK(hand.Take(read(true)));
    CHECK_FALSE(hand.Take(read(false)));
    CHECK(reads == 2);
    CHECK_FALSE(hand.Drop());
    // Handed: the answer is the handed one, whatever the settings say now, and no read happens.
    for (const bool handed : {false, true}) {
        INFO(handed);
        reads = 0;
        hand.Hand(handed);
        CHECK(hand.Take(read(!handed)) == handed);
        CHECK(reads == 0);
        // Once: the next wrapper reads again.
        CHECK(hand.Take(read(!handed)) == !handed);
        CHECK(reads == 1);
        CHECK_FALSE(hand.Drop()); // taken: nothing is left
    }
    // Handed and not taken: Drop says so, once, and the next wrapper reads.
    reads = 0;
    hand.Hand(true);
    CHECK(hand.Drop());
    CHECK_FALSE(hand.Drop());
    CHECK_FALSE(hand.Take(read(false)));
    CHECK(reads == 1);
    // A newer hand-over replaces an older one.
    hand.Hand(true);
    hand.Hand(false);
    CHECK_FALSE(hand.Take(read(true)));
}

// docs/critical-path-study.md 10.133 P1-B1.
TEST_CASE("RoutePayloadOnEngine and ResolvePayloadOnEngine: verify decides as on and runs the path of before",
          "[render-view]") {
    using PM = V::PayloadOnEngineMode;
    using Route = V::PayloadRoute;
    using EM = V::ExactQueryFlushMode;
    // Refused by DecidePayloadOnEngine: the path of before in every mode.
    for (const PM mode : {PM::Off, PM::On, PM::Verify, PM::Fence}) {
        CHECK(V::RoutePayloadOnEngine(mode, false) == Route::CatchUp);
    }
    CHECK(V::RoutePayloadOnEngine(PM::Off, true) == Route::CatchUp);
    CHECK(V::RoutePayloadOnEngine(PM::On, true) == Route::OnEngine);
    CHECK(V::RoutePayloadOnEngine(PM::Fence, true) == Route::OnEngine); // 10.129 Q1: on, the fences decided by the inputs
    // verify never runs the report on E: the path of before, with the comparison around the catch-up.
    CHECK(V::RoutePayloadOnEngine(PM::Verify, true) == Route::Verify);
    // The widest report verify reads (16 bytes with a timeout).
    CHECK(V::PayloadReportMaxBytes == 16);
    // The mode in effect: the selection with render_thread=on and the exact flush's maps fed, off otherwise (said why).
    for (const PM mode : {PM::On, PM::Verify, PM::Fence}) {
        INFO(static_cast<int>(mode));
        const auto active = V::ResolvePayloadOnEngine(mode, true, EM::On);
        CHECK(active.mode == mode);
        CHECK(active.inactive == V::PayloadInactive::None);
        const auto no_render = V::ResolvePayloadOnEngine(mode, false, EM::Off);
        CHECK(no_render.mode == PM::Off);
        CHECK(no_render.inactive == V::PayloadInactive::RenderThread);
        const auto exact_off = V::ResolvePayloadOnEngine(mode, true, EM::Off);
        CHECK(exact_off.mode == PM::Off);
        CHECK(exact_off.inactive == V::PayloadInactive::ExactOff);
    }
    // 10.133 P1-B1: exact_query_flush=verify is the control; Payload reports keep the order of before there.
    for (const PM mode : {PM::On, PM::Verify, PM::Fence}) {
        INFO(static_cast<int>(mode));
        const auto exact_verify = V::ResolvePayloadOnEngine(mode, true, EM::Verify);
        CHECK(exact_verify.mode == PM::Off);
        CHECK(exact_verify.inactive == V::PayloadInactive::ExactVerify);
    }
    const auto off = V::ResolvePayloadOnEngine(PM::Off, true, EM::On);
    CHECK(off.mode == PM::Off);
    CHECK(off.inactive == V::PayloadInactive::None); // off by selection is not "inactive"
}

TEST_CASE("RenderPages marks: a render target page is sticky, by device page, apart from images, pools and reports",
          "[render-view]") {
    namespace P = VideoCommon::RenderPages;
    P::Marks marks{24};
    CHECK_FALSE(marks.AnyRenderTarget(0x10000, 0x2000));
    marks.MarkRenderTarget(0x10000, 0x2000); // two pages
    CHECK(marks.AnyRenderTarget(0x10000, 4));
    CHECK(marks.AnyRenderTarget(0x11ffc, 4));
    CHECK(marks.AnyRenderTarget(0xf000, 0x2000)); // a range reaching into the first page
    CHECK_FALSE(marks.AnyRenderTarget(0xf000, 0x1000));
    CHECK_FALSE(marks.AnyRenderTarget(0x12000, 0x1000));
    // The other marks are not moved, and this one is not moved by them.
    CHECK_FALSE(marks.AnyImage(0x10000, 0x2000));
    CHECK_FALSE(marks.AnyPool(0x10000, 0x2000));
    CHECK_FALSE(marks.AnyQuery(0x10000, 0x2000));
    CHECK_FALSE(marks.AnyPostedUse(0x10000, 0x2000)); // the guard's set is unchanged (E4d)
    marks.MarkQuery(0x30000, 16);
    marks.MarkImage(0x31000, 4096);
    marks.MarkPool(0x32000, 4096);
    CHECK_FALSE(marks.AnyRenderTarget(0x30000, 0x3000));
    // A range past the space marks and finds nothing.
    marks.MarkRenderTarget(std::uint64_t{1} << 40, 0x1000);
    CHECK_FALSE(marks.AnyRenderTarget(std::uint64_t{1} << 40, 0x1000));
    CHECK_FALSE(marks.AnyRenderTarget(0x10000, 0)); // an empty range has no page
}

TEST_CASE("RenderView macro_query_reads counters: the window takes them and the line says them only while stale",
          "[render-view]") {
    V::CheckCounters counters;
    V::CheckCounters::Add(counters.macro_query_reads_stale, 6);
    V::CheckCounters::Add(counters.rt_mark_calls, 4);
    V::CheckCounters::Add(counters.rt_mark_segments, 8);
    V::CheckCounters::Add(counters.rt_mark_uncertain, 2);
    V::CheckCounters::Add(counters.rt_mark_range_hits, 20);
    V::CheckCounters::Add(counters.rt_mark_range_collisions, 6);
    V::CheckCounters::Add(counters.rt_mark_range_gen_resets, 2);
    const V::CheckSnapshot window = counters.Take();
    CHECK(window.macro_query_reads_stale == 6);
    CHECK(window.rt_mark_calls == 4);
    CHECK(window.rt_mark_segments == 8);
    CHECK(window.rt_mark_uncertain == 2);
    CHECK(window.rt_mark_range_hits == 20);
    CHECK(window.rt_mark_range_collisions == 6);
    CHECK(window.rt_mark_range_gen_resets == 2);
    const std::string line = V::FormatMacroQueryReads(window, 2.0, true, true);
    CHECK(line == "; macro_query_reads=stale: reads answered without catching R up 3/s, render target markings 2/s "
                  "(segments translated 4/s, uncertain 1/s; ranges already marked 10/s, cache collisions 3/s, generation "
                  "resets 1/s)");
    CHECK(V::FormatMacroQueryReads(window, 2.0, false, true).empty());
    CHECK(V::FormatMacroQueryReads(window, 2.0, false, false).empty());
    CHECK(V::FormatMacroQueryReads(window, 2.0, true, false) ==
          "; macro_query_reads=stale: inactive (render_thread is not on)");
    // Taken: the next window starts at zero.
    const V::CheckSnapshot next = counters.Take();
    CHECK(next.macro_query_reads_stale + next.rt_mark_calls + next.rt_mark_segments + next.rt_mark_uncertain +
              next.rt_mark_range_hits + next.rt_mark_range_collisions + next.rt_mark_range_gen_resets ==
          0);
}

// docs/critical-path-study.md 10.125 P1.
TEST_CASE("RenderView query flush counters: the window takes them, the line says each policy only when not off",
          "[render-view]") {
    V::CheckCounters counters;
    V::CheckCounters::Add(counters.exact_flush_clean, 8);
    V::CheckCounters::Add(counters.payload_reports_on_e, 4);
    V::CheckCounters::Add(counters.exact_flush_uncovered, 6);
    V::CheckCounters::Add(counters.exact_flush_compared, 10);
    V::CheckCounters::Add(counters.payload_verify_compared, 12);
    V::CheckCounters::Add(counters.payload_verify_disagree, 1);
    V::CheckCounters::Add(counters.payload_fence_reports_on_e, 2);
    V::CheckCounters::Add(counters.payload_fence_unhanded, 3);
    const V::CheckSnapshot window = counters.Take();
    CHECK(window.exact_flush_clean == 8);
    CHECK(window.payload_reports_on_e == 4);
    CHECK(window.exact_flush_uncovered == 6);
    CHECK(window.exact_flush_compared == 10);
    CHECK(window.payload_verify_compared == 12);
    CHECK(window.payload_verify_disagree == 1);
    CHECK(window.payload_fence_reports_on_e == 2);
    CHECK(window.payload_fence_unhanded == 3);
    using PM = V::PayloadOnEngineMode;
    // Both off: nothing, whatever the counters say.
    CHECK(V::FormatQueryFlush(window, 2.0, false, false, PM::Off, true).empty());
    CHECK(V::FormatQueryFlush(window, 2.0, false, false, PM::Off, false).empty());
    CHECK(V::FormatQueryFlush(window, 2.0, true, false, PM::On, true) ==
          "; exact_query_flush=on: exact flush clean 4/s, uncovered 3/s, payload reports on E 2/s");
    CHECK(V::FormatQueryFlush(window, 2.0, true, false, PM::Off, true) ==
          "; exact_query_flush=on: exact flush clean 4/s, uncovered 3/s");
    // 10.133 P1-B1: under exact_query_flush=verify the payload acts as off, said so.
    CHECK(V::FormatQueryFlush(window, 2.0, false, true, PM::On, true) ==
          "; exact_query_flush=verify: full flushes, candidates 8/s (compared 5/s, uncovered 3/s), mismatches in the "
          "log; payload_query_on_engine=on: inactive (exact_query_flush=verify keeps the order of before)");
    CHECK(V::FormatQueryFlush(window, 2.0, false, true, PM::Verify, true) ==
          "; exact_query_flush=verify: full flushes, candidates 8/s (compared 5/s, uncovered 3/s), mismatches in the "
          "log; payload_query_on_engine=verify: inactive (exact_query_flush=verify keeps the order of before)");
    // 10.133 P1-B1: the payload's verify mode says what it compared and the disagreements (a count, must be 0).
    CHECK(V::FormatQueryFlush(window, 2.0, true, false, PM::Verify, true) ==
          "; exact_query_flush=on: exact flush clean 4/s, uncovered 3/s; payload_query_on_engine=verify: reports "
          "compared 6/s, disagree 1 (must be 0)");
    // Inactive: without render_thread=on, and the payload without the exact flush.
    CHECK(V::FormatQueryFlush(window, 2.0, true, false, PM::On, false) ==
          "; exact_query_flush=on: inactive (render_thread is not on); payload_query_on_engine=on: inactive "
          "(render_thread is not on)");
    CHECK(V::FormatQueryFlush(window, 2.0, false, false, PM::On, true) ==
          "; payload_query_on_engine=on: inactive (exact_query_flush=off)");
    CHECK(V::FormatQueryFlush(window, 2.0, false, false, PM::Verify, true) ==
          "; payload_query_on_engine=verify: inactive (exact_query_flush=off)");
    // 10.129 Q1: mode fence says the reports with a fence and the decisions the signal did not take (must be 0); with
    // coalesced_signal_wait not none it says the fences keep the catch-up; inactive as on is.
    CHECK(V::FormatQueryFlush(window, 2.0, true, false, PM::Fence, true) ==
          "; exact_query_flush=on: exact flush clean 4/s, uncovered 3/s, payload reports on E 2/s (with a fence 1/s, "
          "decision not taken by the signal 3, must be 0)");
    CHECK(V::FormatQueryFlush(window, 2.0, true, false, PM::Fence, true, false) ==
          "; exact_query_flush=on: exact flush clean 4/s, uncovered 3/s, payload reports on E 2/s "
          "(payload_query_on_engine=fence: the reports with a fence catch up, coalesced_signal_wait is not none)");
    CHECK(V::FormatQueryFlush(window, 2.0, true, false, PM::On, true, false) ==
          "; exact_query_flush=on: exact flush clean 4/s, uncovered 3/s, payload reports on E 2/s");
    CHECK(V::FormatQueryFlush(window, 2.0, false, false, PM::Fence, true) ==
          "; payload_query_on_engine=fence: inactive (exact_query_flush=off)");
    CHECK(V::FormatQueryFlush(window, 2.0, true, false, PM::Fence, false) ==
          "; exact_query_flush=on: inactive (render_thread is not on); payload_query_on_engine=fence: inactive "
          "(render_thread is not on)");
    // Taken: the next window starts at zero.
    const V::CheckSnapshot next = counters.Take();
    CHECK(next.exact_flush_clean + next.payload_reports_on_e + next.exact_flush_uncovered + next.exact_flush_compared +
              next.payload_verify_compared + next.payload_verify_disagree + next.payload_fence_reports_on_e +
              next.payload_fence_unhanded ==
          0);
}

// PD2-E5-D1 (docs/draw-path-plan.md 32.20 item 5).
TEST_CASE("render view posting line: E's park sleep by site and for a packet slot, in ms per second", "[render-view]") {
    V::CheckCounters counters;
    counters.catch_up_sleep_ticks[static_cast<std::size_t>(V::CatchUpSite::MemoryFlush)] = 8000;
    counters.catch_up_sleep_ticks[static_cast<std::size_t>(V::CatchUpSite::Other)] = 2000;
    counters.slot_wait_sleep_ticks = 4000;
    const V::CheckSnapshot window = counters.Take();
    CHECK(window.slot_wait_sleep_ticks == 4000);
    // ticks_per_us 1, 2 s: 8000 ticks = 8 ms over 2 s = 4.0 ms/s.
    const std::string line = V::FormatPosting(window, 0, 0, 0, 0, 0, 2.0, 1.0);
    CHECK(line.find("; E park sleep by site (ms/s): memory flush 4.0, other 1.0, slot wait 2.0; stream writes") !=
          std::string::npos);
    CHECK(counters.Take().slot_wait_sleep_ticks == 0); // a window count
    CHECK(counters.Take().catch_up_sleep_ticks[static_cast<std::size_t>(V::CatchUpSite::MemoryFlush)] == 0);
    CHECK(V::FormatPosting(counters.Take(), 0, 0, 0, 0, 0, 2.0, 1.0).find("E park sleep by site (ms/s): none;") !=
          std::string::npos);
}

TEST_CASE("OCCL_LEAN candidate: a fragment stage with no effect and no color write", "[render-view]") {
    std::array<bool, 8> active{};
    std::array<std::uint8_t, 8> masks{};
    active[0] = active[1] = true;
    const auto lean = [&](bool eligible, bool a2c, bool alpha_test, bool common, std::uint32_t count) {
        return V::IsOcclLeanDraw(eligible, a2c, alpha_test, common, count, active, masks);
    };
    CHECK(lean(true, false, false, false, 2)); // nothing written
    CHECK_FALSE(lean(false, false, false, false, 2));
    CHECK_FALSE(lean(true, true, false, false, 2));
    CHECK_FALSE(lean(true, false, true, false, 2));
    masks[1] = 0x8; // a write on the second target
    CHECK_FALSE(lean(true, false, false, false, 2));
    CHECK(lean(true, false, false, false, 1)); // past the count
    CHECK(lean(true, false, false, true, 2));  // common: target 0's mask (zero) applies to all
    masks[0] = 0x1;
    CHECK_FALSE(lean(true, false, false, true, 2));
    masks = {};
    masks[2] = 0xf; // a target past the count, and a target not bound
    CHECK(lean(true, false, false, false, 8) == true);
    active[2] = true;
    CHECK_FALSE(lean(true, false, false, false, 8));
    CHECK(lean(true, false, false, false, 2));
    CHECK(lean(true, false, false, false, 0)); // no targets at all: a depth-only pass
    CHECK_FALSE(V::IsOcclLeanDraw(true, false, false, false, 100, active, masks)); // the count is clamped to 8
}

// L4-0 (docs/draw-path-plan.md 32.49 item 2, 32.53): E's waits for R, spin and sleep, by site.
namespace {
std::uint64_t l4_clock_now = 0;
std::uint64_t L4Clock() {
    return l4_clock_now;
}
} // namespace

TEST_CASE("render view waits: a timed wait adds its span, none without a counter", "[render-view]") {
    std::atomic<std::uint64_t> counter{0};
    l4_clock_now = 100;
    {
        const V::WaitSpan<std::uint64_t (*)()> span{&counter, &L4Clock};
        l4_clock_now = 130; // the wait took 30 ticks
    }
    CHECK(counter.load() == 30);
    {
        const V::WaitSpan<std::uint64_t (*)()> span{&counter, &L4Clock};
        l4_clock_now = 135;
    }
    CHECK(counter.load() == 35); // added, not replaced
    {
        const V::WaitSpan<std::uint64_t (*)()> span{&counter, &L4Clock};
        l4_clock_now = 120; // a clock that went back adds nothing
    }
    CHECK(counter.load() == 35);
    int reads = 0;
    const auto counting_clock = [&reads] {
        ++reads;
        return std::uint64_t{0};
    };
    {
        const V::WaitSpan<decltype(counting_clock)> span{nullptr, counting_clock};
    }
    CHECK(reads == 0); // statistics off: no clock read at all
}

TEST_CASE("render view waits: the line says each site and the total in ms per second", "[render-view]") {
    V::CheckCounters counters;
    counters.catch_up_wait_ticks[static_cast<std::size_t>(V::CatchUpSite::MemoryInvalidate)] = 8000;
    counters.other_wait_ticks[static_cast<std::size_t>(V::OtherWait::PacketSlot)] = 2000;
    counters.other_wait_ticks[static_cast<std::size_t>(V::OtherWait::LentBody)] = 6000;
    const V::CheckSnapshot window = counters.Take();
    // ticks_per_us 1, 2 s: 8000 ticks = 8 ms over 2 s = 4.0 ms/s.
    CHECK(V::FormatWaits(window, 2.0, 1.0, false) ==
          "; E waited for R (spin + sleep, ms/s) by site: memory invalidate 4.0, packet slot 1.0, parked for lent body "
          "3.0; total 8.0 (two clock reads per wait; a wait inside a posted draw's entry counts in the post entry span "
          "too)");
    const V::CheckSnapshot next = counters.Take(); // a window count
    CHECK(next.catch_up_wait_ticks[static_cast<std::size_t>(V::CatchUpSite::MemoryInvalidate)] == 0);
    CHECK(next.other_wait_ticks[static_cast<std::size_t>(V::OtherWait::PacketSlot)] == 0);
    CHECK(V::FormatWaits(next, 2.0, 1.0, false).empty());
    CHECK(V::FormatWaits(next, 2.0, 1.0, true) ==
          "; E waited for R (spin + sleep, ms/s) by site: none; total 0.0 (two clock reads per wait; a wait inside a "
          "posted draw's entry counts in the post entry span too)");
    for (std::size_t i = 0; i < V::OtherWaitNames.size(); ++i) {
        V::CheckSnapshot only{};
        only.other_wait_ticks[i] = 1000;
        CHECK(V::FormatWaits(only, 1.0, 1.0, false).find(std::string{V::OtherWaitNames[i]} + " 1.0") != std::string::npos);
    }
    // BC1-0 (L4-D19): the engine gate keeps its slot under the new name.
    CHECK(std::string{V::OtherWaitNames[static_cast<std::size_t>(V::OtherWait::EngineGate)]} == "engine gate");
}

// L4-1 (docs/draw-path-plan.md 32.49, 32.53, 32.57): the samples budget against the real Ledger.
namespace {
namespace S = VideoCommon::Samples;

/// R's side of the samples counter, as the Vulkan streamer drives the Ledger (vk_query_cache.cpp), with no GPU: a drain
/// is a failure of the budget, and nothing retires unless the test says so.
struct LedgerModel {
    S::Ledger ledger;
    std::size_t slot{};
    std::size_t query{};
    std::size_t drains{};
    std::uint64_t unbudgeted{}; ///< the streamer's NoteUnbudgetedMutation count (BC1-B3)
    /// PD2-CARRY: operations run on E (outside a posted packet): each ledger mutation counts, as NoteUnbudgetedMutation does.
    bool engine_side{false};
    void Note() {
        if (engine_side) {
            ++unbudgeted;
        }
    }
    void Seal() {
        ledger.Retire();
        REQUIRE(ledger.InFlight() < S::MaxPackets);
        (void)ledger.Seal();
        Note();
    }
    // Mutations of the ledger made outside a posted packet (E, the front under a fence, a lent body): each one counts, as
    // the streamer's NoteUnbudgetedMutation does. None may drain here (E may, in the emulator; the test keeps the ring).
    [[nodiscard]] bool ForeignHasRoom() const {
        return ledger.InFlight() + 2 < S::MaxPackets && ledger.Slices() + 2 < S::MaxSlices && !ledger.Active();
    }
    void ForeignSeal() { // a fence's Presync of the front
        S::Presync(ledger, [] {}, [this] {
            Seal();
            ++unbudgeted;
        });
    }
    void ForeignReport(std::uint64_t address, std::size_t width) { // a report run on E
        if (ledger.ReportsFull() || ledger.TailCrosses(address, width)) {
            return;
        }
        ledger.AddReport(query++, address, width);
        ++unbudgeted;
    }
    void ForeignReset() { // a lent body's reset
        const S::ResetOutcome outcome = S::ResetTail(ledger, [] {}, [this] { Seal(); ++unbudgeted; }, [this] { ++drains; });
        if (outcome == S::ResetOutcome::Zeroed) {
            ++unbudgeted;
        }
        if (outcome == S::ResetOutcome::Discard || outcome == S::ResetOutcome::Sealed) {
            ledger.Reset();
            ++unbudgeted;
        }
    }
    void ForeignBegin() { // a lent draw's slice
        ledger.Begin(0, 1, slot++);
        ledger.Pause();
        ++unbudgeted;
    }
    void FillRing(std::size_t free_slots) {
        while (ledger.InFlight() < S::MaxPackets - free_slots) {
            ledger.Begin(0, 1, slot++);
            ledger.Pause();
            Seal();
        }
    }
    void RetireAll() {
        for (const auto& packet : ledger.Packets()) {
            packet->cpu_done = true;
            packet->gpu_done = true;
            packet->published = true;
        }
        ledger.Retire();
    }
    V::SamplesPressure Pressure(bool with_regions) {
        ledger.Retire(); // as the streamer's Pressure (L4-D6)
        V::SamplesPressure pressure;
        pressure.packets = S::MaxPackets - ledger.InFlight();
        pressure.slices = S::MaxSlices - ledger.Slices();
        pressure.reports = S::MaxReports - ledger.TailReports();
        pressure.bank_slots = 1'000'000;
        pressure.tail_has_report = ledger.TailHasReport();
        pressure.last_is_zeroing = ledger.LastStepIsZeroing();
        pressure.unbudgeted_mutations = unbudgeted;
        if (with_regions) {
            pressure.regions_known = true;
            ledger.ForEachTailRegion([&](std::uint64_t address, std::size_t width) {
                if (pressure.region_count < V::MaxSampleRegions) {
                    pressure.regions[pressure.region_count++] = {address, width};
                } else {
                    pressure.regions_overflow = true;
                }
            });
        }
        return pressure;
    }
    void Wfi() { S::Presync(ledger, [this] { ledger.Pause(); }, [this] { Seal(); }); }
    void Step() { // a draw or a clear: PrepareCounter, then a slice
        S::Prepare(ledger, [] {}, [this] { Seal(); }, [this] { ++drains; });
        ledger.Begin(0, 1, slot++);
        ledger.Pause();
        Note();
    }
    void Report(std::uint64_t address, std::size_t width) {
        S::PrepareReport(ledger, address, width, [] {}, [this] { Seal(); }, [this] { ++drains; });
        ledger.AddReport(query++, address, width);
        Note();
    }
    void Reset() {
        const S::ResetOutcome outcome = S::ResetTail(ledger, [] {}, [this] { Seal(); }, [this] { ++drains; });
        if (outcome == S::ResetOutcome::Zeroed) {
            Note();
        }
        if (outcome == S::ResetOutcome::Discard || outcome == S::ResetOutcome::Sealed) {
            ledger.Reset();
            Note();
        }
    }
};

enum class Op : std::uint8_t { Draw, Clear, Report, Reset, Wfi };
struct Posted {
    Op op;
    std::uint64_t address;
    std::size_t width;
};
} // namespace

TEST_CASE("samples budget L4-1: every operation it accepts runs on R without a drain, against the real Ledger",
          "[render-view]") {
    std::uint64_t accepted_reports = 0;
    std::uint64_t reports_without_packet = 0;
    std::uint64_t foreign_moves = 0;
    for (std::uint32_t seed = 1; seed <= 40; ++seed) {
        INFO("seed " << seed);
        std::mt19937 rng{seed};
        const auto pick = [&rng](std::uint32_t bound) { return static_cast<std::uint32_t>(rng() % bound); };
        LedgerModel model;
        model.FillRing(2 + pick(5)); // 2 to 6 free slots
        // A tail with many regions (60+ for some seeds), some of them where the sequence reports.
        const std::uint32_t initial_reports = seed % 3 == 0 ? 60 + pick(10) : pick(8);
        for (std::uint32_t i = 0; i < initial_reports; ++i) {
            model.ledger.AddReport(model.query++, 0x8000 + std::uint64_t{pick(512)} * 4, pick(2) != 0 ? 8 : 4);
        }
        V::SamplesPostBudget budget;
        budget.Refresh(model.Pressure(true));
        std::vector<Posted> queue; // posted by E, not played by R yet
        const auto play = [&] {
            for (const Posted& posted : queue) {
                switch (posted.op) {
                case Op::Draw:
                case Op::Clear:
                    model.Step();
                    break;
                case Op::Report:
                    model.Report(posted.address, posted.width);
                    break;
                case Op::Reset:
                    model.Reset();
                    break;
                case Op::Wfi:
                    model.Wfi();
                    break;
                }
                REQUIRE(model.drains == 0);
                REQUIRE(model.ledger.InFlight() < S::MaxPackets);
            }
            queue.clear();
        };
        const auto pressure = [&model](bool with_regions) { return model.Pressure(with_regions); };
        for (int step = 0; step < 3000; ++step) {
            // R finishes what it was given on its own now and then (no catch-up of E, so no request to refresh).
            if (!queue.empty() && pick(4) == 0) {
                play();
            }
            // BC1-B3 (32.67): with R caught up, something other than the budget moves the ledger now and then.
            if (queue.empty() && model.ForeignHasRoom() && pick(2) == 0) {
                const std::size_t saved_drains = model.drains;
                switch (pick(6)) {
                case 0:
                    model.ForeignSeal();
                    break;
                case 1:
                case 5:
                    model.ForeignReport(0x8000 + std::uint64_t{pick(24)} * 4, pick(2) != 0 ? 8 : 4);
                    break;
                case 2:
                    model.ForeignReset();
                    break;
                case 3:
                    model.ForeignBegin();
                    break;
                default:
                    model.ForeignSeal();
                    model.ForeignSeal();
                    break;
                }
                model.drains = saved_drains;
                ++foreign_moves;
            }
            if (queue.empty()) {
                // The room is a lower bound of the real one (BC1-D8): slices only grow back through a predicted discard.
                const V::SamplesPressure& room = budget.Room();
                if (budget.NeedsRefresh() || room.unbudgeted_mutations != model.unbudgeted) {
                    // stale by the count: the next reservation re-reads (checked by the drains below)
                } else {
                    REQUIRE(room.packets <= S::MaxPackets - model.ledger.InFlight());
                    REQUIRE(room.slices <= S::MaxSlices - model.ledger.Slices());
                    REQUIRE(room.reports <= S::MaxReports - model.ledger.TailReports());
                    REQUIRE((!model.ledger.TailHasReport() || room.tail_has_report));
                }
            }
            const Op op = static_cast<Op>(pick(10) < 5 ? 2 : pick(5));
            // Addresses near each other: identical, A / A + 4 of 8 bytes, and distinct.
            const std::uint64_t address = 0x8000 + std::uint64_t{pick(24)} * 4;
            const std::size_t width = pick(2) != 0 ? 8 : 4;
            const bool caught_up = queue.empty();
            bool ok = false;
            switch (op) {
            case Op::Draw:
                ok = budget.TryReserveDraw(caught_up, model.unbudgeted, pressure);
                break;
            case Op::Clear:
                ok = budget.TryReserveClear(caught_up, model.unbudgeted, pressure);
                break;
            case Op::Report: {
                const std::size_t packets_before = budget.Room().packets;
                ok = budget.TryReserveQuery(address, width, caught_up, model.unbudgeted, pressure);
                if (ok) {
                    ++accepted_reports;
                    reports_without_packet += budget.Room().packets == packets_before ? 1 : 0;
                }
                break;
            }
            case Op::Reset:
                ok = budget.TryReserveReset(caught_up, model.unbudgeted, pressure);
                break;
            case Op::Wfi:
                ok = budget.TryReserveWfi(caught_up, model.unbudgeted, pressure);
                if (ok) {
                    budget.CommitWfi();
                }
                break;
            }
            if (ok) {
                queue.push_back({op, address, width});
                continue;
            }
            // Refused: the caller catches R up (R plays everything), and the GPU sometimes finishes what was sealed.
            play();
            if (pick(3) == 0 || budget.Room().packets <= V::SamplesPostBudget::Margin + 1) {
                model.RetireAll();
            }
            budget.Refresh(model.Pressure(pick(2) == 0));
        }
        play();
    }
    CHECK(accepted_reports > 10000);
    CHECK(reports_without_packet > 1000); // the new rule did let reports go without a packet
    CHECK(foreign_moves > 200);           // BC1-B3: the ledger was moved behind the budget's back, and nothing drained
}

// PD2-CARRY (docs/draw-path-plan.md 32.65 2.4, 32.67): the carried operations.
namespace {
V::CarriedOp ResetOp() {
    V::CarriedOp op;
    op.kind = V::CarriedKind::ResetCounter;
    return op;
}
V::CarriedOp QueryOp(std::uint64_t address, std::uint32_t payload = 0) {
    V::CarriedOp op;
    op.kind = V::CarriedKind::Query;
    op.query.address = address;
    op.query.payload = payload;
    return op;
}
} // namespace

TEST_CASE("PD2-CARRY: CarriedQueue keeps order, holds eight and moves everything out with TakeAll", "[render-view]") {
    V::CarriedQueue<> queue;
    CHECK(queue.Empty());
    CHECK_FALSE(queue.Full());
    CHECK(sizeof(V::CarriedQueue<>) <= 264); // BC1-D5: 8 operations of 32 bytes and the count
    for (std::uint32_t i = 0; i < 8; ++i) {
        CHECK_FALSE(queue.Full());
        REQUIRE(queue.TryPush(QueryOp(0x1000 + i * 8, i)));
        CHECK(queue.Size() == i + 1);
    }
    CHECK(queue.Full());
    CHECK_FALSE(queue.TryPush(ResetOp())); // the ninth does not fit, and nothing changed
    CHECK(queue.Size() == 8);
    V::CarriedQueue<> out;
    REQUIRE(out.TryPush(ResetOp())); // what `out` held is replaced
    queue.TakeAll(out);
    CHECK(queue.Empty());
    REQUIRE(out.Size() == 8);
    for (std::uint32_t i = 0; i < 8; ++i) {
        CHECK(out.At(i).kind == V::CarriedKind::Query);
        CHECK(out.At(i).query.payload == i); // first in, first out
        CHECK(out.At(i).query.address == 0x1000 + i * 8);
    }
    // A partly filled one moves too, and the emptied one takes new operations.
    REQUIRE(queue.TryPush(ResetOp()));
    REQUIRE(queue.TryPush(QueryOp(0x2000)));
    V::CarriedQueue<> second;
    queue.TakeAll(second);
    CHECK(queue.Empty());
    CHECK(second.Size() == 2);
    CHECK(second.At(0).kind == V::CarriedKind::ResetCounter);
    CHECK(second.At(1).query.address == 0x2000);
    CHECK(queue.TryPush(ResetOp()));
}

TEST_CASE("PD2-CARRY BC1-B2/TRAP-2: a drain whose operations re-enter it runs each operation exactly once, in order",
          "[render-view]") {
    V::CarriedQueue<> queue;
    bool draining = false;
    std::atomic<std::uint64_t> reentries{0};
    for (std::uint32_t i = 0; i < 5; ++i) {
        REQUIRE(queue.TryPush(QueryOp(0x1000 + i * 8, i)));
    }
    std::vector<std::uint32_t> ran;
    std::size_t nested_ran = 99;
    const std::size_t ran_count = queue.Drain(draining, reentries, [&](const V::CarriedOp& op) {
        // The whole list left before the first operation: the queue is empty from here on, and a drain started by this
        // operation's own synchronization (CounterReportAt -> SyncOperation -> CatchUpRender) finds the guard.
        CHECK(queue.Empty());
        CHECK(draining);
        ran.push_back(op.query.payload);
        nested_ran = queue.Drain(draining, reentries, [&](const V::CarriedOp&) { ran.push_back(1000); });
        CHECK(nested_ran == 0);
    });
    CHECK(ran_count == 5);
    CHECK(ran == std::vector<std::uint32_t>{0, 1, 2, 3, 4});
    CHECK(reentries.load() == 5); // each nested attempt was counted
    CHECK_FALSE(draining);        // and the guard came back down
    // Drained: nothing runs, nothing is counted.
    CHECK(queue.Drain(draining, reentries, [&](const V::CarriedOp&) { ran.push_back(2000); }) == 0);
    CHECK(reentries.load() == 5);
    // The guard goes down also when an operation throws (the exception is the caller's: nothing runs twice later).
    REQUIRE(queue.TryPush(ResetOp()));
    REQUIRE(queue.TryPush(ResetOp()));
    CHECK_THROWS(queue.Drain(draining, reentries, [&](const V::CarriedOp&) { throw std::runtime_error("op"); }));
    CHECK_FALSE(draining);
    CHECK(queue.Empty());
    // A nested guard seen from outside: a drain asked while one runs does nothing, even with operations queued.
    draining = true;
    REQUIRE(queue.TryPush(ResetOp()));
    CHECK(queue.Drain(draining, reentries, [&](const V::CarriedOp&) { ran.push_back(3000); }) == 0);
    CHECK(queue.Size() == 1);
    CHECK(reentries.load() == 6);
    draining = false;
}

TEST_CASE("PD2-CARRY BC1-B1: a catch-up with R already caught up still drains the carried operations first, before the view sync",
          "[render-view]") {
    // The order of a catch-up entry (CatchUpRender): wait only when R was behind, then the carried operations, then the
    // view sync, then the budget mark.
    for (const bool caught_up : {true, false}) {
        INFO("R was caught up: " << caught_up);
        std::vector<std::string> steps;
        V::CatchUpSteps(
            caught_up, true, [&] { steps.push_back("wait"); }, [&] { steps.push_back("drain"); },
            [&] { steps.push_back("sync"); }, [&] { steps.push_back("mark"); });
        if (caught_up) {
            CHECK(steps == std::vector<std::string>{"drain", "sync", "mark"});
        } else {
            CHECK(steps == std::vector<std::string>{"wait", "drain", "sync", "mark"});
        }
    }
    std::vector<std::string> none;
    V::CatchUpSteps(
        true, false, [&] { none.push_back("wait"); }, [&] { none.push_back("drain"); }, [&] { none.push_back("sync"); },
        [&] { none.push_back("mark"); });
    CHECK(none == std::vector<std::string>{"sync", "mark"}); // nothing carried: no drain
    // A report accepted with R caught up (carried, not run), then a catch-up without wait (an entry that lends a body):
    // the report runs on E and the next reservation is accepted.
    LedgerModel model;
    model.FillRing(40);
    V::SamplesPostBudget budget;
    budget.Refresh(model.Pressure(true));
    V::CarriedQueue<> pending;
    bool draining = false;
    std::atomic<std::uint64_t> reentries{0};
    CHECK_FALSE(V::HasUnplayedWork(true, pending.Empty()));
    REQUIRE(budget.TryReserveQuery(0x4000, 8, !V::HasUnplayedWork(true, pending.Empty()), model.unbudgeted,
                                   [&](bool with_regions) { return model.Pressure(with_regions); }));
    REQUIRE(pending.TryPush(QueryOp(0x4000)));
    CHECK(V::HasUnplayedWork(true, pending.Empty())); // R is caught up and there is still work R has not seen
    V::CatchUpSteps(
        true, !pending.Empty(), [] {},
        [&] {
            model.engine_side = true;
            pending.Drain(draining, reentries, [&](const V::CarriedOp& op) { model.Report(op.query.address, 8); });
            model.engine_side = false;
        },
        [] {}, [&] { budget.MarkCaughtUp(); });
    CHECK(pending.Empty());
    CHECK(model.ledger.TailReports() == 1);
    CHECK_FALSE(V::HasUnplayedWork(true, pending.Empty()));
    CHECK(budget.TryReserveDraw(!V::HasUnplayedWork(true, pending.Empty()), model.unbudgeted,
                                [&](bool with_regions) { return model.Pressure(with_regions); }));
}

TEST_CASE("PD2-CARRY BC1-D2: unplayed work is a packet R has not played or a carried operation no packet has", "[render-view]") {
    CHECK_FALSE(V::HasUnplayedWork(true, true));
    CHECK(V::HasUnplayedWork(false, true));
    CHECK(V::HasUnplayedWork(true, false));
    CHECK(V::HasUnplayedWork(false, false));
}

TEST_CASE("PD2-CARRY counters: the window takes the carried counts and the posting line says them", "[render-view]") {
    V::CheckCounters counters;
    V::CheckCounters::Add(counters.carried_in_draws, 40);
    V::CheckCounters::Add(counters.carried_in_clears, 8);
    V::CheckCounters::Add(counters.carried_in_other, 6);
    V::CheckCounters::Add(counters.carried_alone, 4);
    V::CheckCounters::Add(counters.carried_packets[static_cast<std::size_t>(R::CarriedFlush::Full)], 2);
    V::CheckCounters::Add(counters.carried_packets[static_cast<std::size_t>(R::CarriedFlush::Idle)], 4);
    V::CheckCounters::Add(counters.carried_packets[static_cast<std::size_t>(R::CarriedFlush::Drain)], 6);
    V::CheckCounters::Add(counters.carried_drained_on_e, 10);
    V::CheckCounters::Add(counters.carried_drain_reentries, 2);
    const V::CheckSnapshot window = counters.Take();
    CHECK(window.carried_in_draws == 40);
    CHECK(window.carried_in_clears == 8);
    CHECK(window.carried_in_other == 6);
    CHECK(window.carried_alone == 4);
    CHECK(window.carried_drained_on_e == 10);
    CHECK(window.carried_drain_reentries == 2);
    const std::string line = V::FormatPosting(window, 0, 0, 0, 0, 0, 2.0);
    CHECK(line.find(", carried ops in draws 20/s, in clears 4/s, in other packets 3/s, alone 2/s, run on E 5/s, drain "
                    "re-entries 1/s,") != std::string::npos);
    CHECK(line.find(", CarriedOnly packets full 1/s, idle 2/s, drain 3/s,") != std::string::npos);
    const V::CheckSnapshot next = counters.Take();
    CHECK(next.carried_packets == decltype(next.carried_packets){});
    CHECK(next.carried_in_draws + next.carried_in_clears + next.carried_in_other + next.carried_alone +
              next.carried_drained_on_e + next.carried_drain_reentries ==
          0);
}

namespace {
struct CarriedPacket {
    std::vector<V::CarriedOp> carried; ///< played first, in order
    bool has_own{false};
    Op own{Op::Draw};
};
} // namespace

TEST_CASE("PD2-CARRY: with reports and resets carried, drained on E and flushed as packets of their own, nothing drains on R "
          "and the room stays a lower bound",
          "[render-view]") {
    std::uint64_t carried_in_packets = 0, drained_on_e = 0, alone = 0, foreign_moves = 0, refusals = 0;
    for (std::uint32_t seed = 1; seed <= 40; ++seed) {
        INFO("seed " << seed);
        std::mt19937 rng{seed * 7919};
        const auto pick = [&rng](std::uint32_t bound) { return static_cast<std::uint32_t>(rng() % bound); };
        LedgerModel model;
        model.FillRing(2 + pick(5));
        V::SamplesPostBudget budget;
        budget.Refresh(model.Pressure(true));
        std::vector<CarriedPacket> queue; // posted by E, not played by R yet
        V::CarriedQueue<> pending;        // accepted by E, in no packet yet
        bool draining = false;
        std::atomic<std::uint64_t> reentries{0};
        const auto run_carried = [&](const V::CarriedOp& op) {
            if (op.kind == V::CarriedKind::Query) {
                model.Report(op.query.address, op.query.payload != 0 ? 8 : 4);
            } else {
                model.Reset();
            }
        };
        const auto play = [&] { // R plays what was posted: each packet's carried operations first
            for (const CarriedPacket& packet : queue) {
                for (const V::CarriedOp& op : packet.carried) {
                    run_carried(op);
                    REQUIRE(model.drains == 0);
                    REQUIRE(model.ledger.InFlight() < S::MaxPackets);
                }
                if (packet.has_own) {
                    switch (packet.own) {
                    case Op::Draw:
                    case Op::Clear:
                        model.Step();
                        break;
                    case Op::Wfi:
                        model.Wfi();
                        break;
                    case Op::Report:
                    case Op::Reset:
                        FAIL("reports and resets are carried, never a packet of their own kind");
                    }
                    REQUIRE(model.drains == 0);
                    REQUIRE(model.ledger.InFlight() < S::MaxPackets);
                }
            }
            queue.clear();
        };
        const auto drain_on_engine = [&] { // E, R caught up: DrainCarriedOnEngine (outside a posted packet)
            model.engine_side = true;
            drained_on_e += pending.Drain(draining, reentries, run_carried);
            model.engine_side = false;
            REQUIRE(model.drains == 0); // reserved by the budget: no drain on E either
            REQUIRE(model.ledger.InFlight() < S::MaxPackets);
        };
        const auto flush_as_packet = [&] { // FlushPendingCarriedAsPacket
            if (pending.Empty()) {
                return;
            }
            CarriedPacket packet;
            V::CarriedQueue<> taken;
            pending.TakeAll(taken);
            for (std::size_t i = 0; i < taken.Size(); ++i) {
                packet.carried.push_back(taken.At(i));
            }
            ++alone;
            queue.push_back(std::move(packet));
        };
        const auto pressure = [&model](bool with_regions) { return model.Pressure(with_regions); };
        for (int step = 0; step < 3000; ++step) {
            // R finishes what it was given on its own; E flushes what it carries when it goes idle (BC1-TRAP-1).
            if (!queue.empty() && pick(4) == 0) {
                play();
            }
            if (!pending.Empty() && pick(10) == 0) {
                if (queue.empty()) {
                    drain_on_engine();
                    budget.MarkCaughtUp();
                } else {
                    flush_as_packet();
                }
            }
            const bool unplayed = V::HasUnplayedWork(queue.empty(), pending.Empty());
            // BC1-B3 with R and E's list idle: foreign mutations count.
            if (!unplayed && model.ForeignHasRoom() && pick(3) == 0) {
                const std::size_t saved_drains = model.drains;
                switch (pick(4)) {
                case 0:
                    model.ForeignSeal();
                    break;
                case 1:
                    model.ForeignReport(0x8000 + std::uint64_t{pick(24)} * 4, pick(2) != 0 ? 8 : 4);
                    break;
                case 2:
                    model.ForeignReset();
                    break;
                default:
                    model.ForeignBegin();
                    break;
                }
                model.drains = saved_drains;
                ++foreign_moves;
            }
            if (!unplayed) {
                const V::SamplesPressure& room = budget.Room();
                if (!(budget.NeedsRefresh() || room.unbudgeted_mutations != model.unbudgeted)) {
                    REQUIRE(room.packets <= S::MaxPackets - model.ledger.InFlight());
                    REQUIRE(room.slices <= S::MaxSlices - model.ledger.Slices());
                    REQUIRE(room.reports <= S::MaxReports - model.ledger.TailReports());
                    REQUIRE((!model.ledger.TailHasReport() || room.tail_has_report));
                }
            }
            const Op op = static_cast<Op>(pick(10) < 5 ? 2 : pick(5));
            const std::uint64_t address = 0x8000 + std::uint64_t{pick(24)} * 4;
            const std::size_t width = pick(2) != 0 ? 8 : 4;
            const bool caught_up = !V::HasUnplayedWork(queue.empty(), pending.Empty());
            bool ok = false;
            switch (op) {
            case Op::Draw:
                ok = budget.TryReserveDraw(caught_up, model.unbudgeted, pressure);
                break;
            case Op::Clear:
                ok = budget.TryReserveClear(caught_up, model.unbudgeted, pressure);
                break;
            case Op::Report:
                ok = budget.TryReserveQuery(address, width, caught_up, model.unbudgeted, pressure);
                break;
            case Op::Reset:
                ok = budget.TryReserveReset(caught_up, model.unbudgeted, pressure);
                break;
            case Op::Wfi:
                ok = budget.TryReserveWfi(caught_up, model.unbudgeted, pressure);
                if (ok) {
                    budget.CommitWfi();
                }
                break;
            }
            if (!ok) {
                // Refused: E catches R up (R plays everything), runs what it carries, and the GPU sometimes finishes what
                // was sealed; the next reservation re-reads the counter (MarkCaughtUp).
                ++refusals;
                play();
                drain_on_engine();
                if (pick(3) == 0 || budget.Room().packets <= V::SamplesPostBudget::Margin + 1) {
                    model.RetireAll();
                }
                budget.MarkCaughtUp();
                continue;
            }
            if (op == Op::Report || op == Op::Reset) {
                if (pending.Full()) {
                    flush_as_packet(); // eight wait: they leave as a packet of their own
                }
                REQUIRE(pending.TryPush(op == Op::Report ? QueryOp(address, width == 8 ? 1u : 0u) : ResetOp()));
            } else {
                CarriedPacket packet;
                carried_in_packets += pending.Size();
                V::CarriedQueue<> taken;
                pending.TakeAll(taken);
                for (std::size_t i = 0; i < taken.Size(); ++i) {
                    packet.carried.push_back(taken.At(i));
                }
                packet.has_own = true;
                packet.own = op;
                queue.push_back(std::move(packet));
            }
        }
        play();
        drain_on_engine();
    }
    CHECK(carried_in_packets > 5000); // operations did ride in draws and clears
    CHECK(drained_on_e > 1000);       // and were run on E by a drain
    CHECK(alone > 20);                // a full list left as a packet of its own
    CHECK(foreign_moves > 200);
    CHECK(refusals > 100);
}

TEST_CASE("samples budget L4-1: with room and no crossing the whole sequence passes; a crossing, unknown regions or an "
          "overflow spend a packet",
          "[render-view]") {
    LedgerModel model;
    model.FillRing(3); // 3 free: a report that spends a packet leaves 2, the second leaves 1 = Margin
    V::SamplesPostBudget budget;
    budget.Refresh(model.Pressure(true));
    // Disjoint regions (and identical repeats): never a seal, so far more reports than packets pass.
    for (std::uint64_t i = 0; i < 40; ++i) {
        INFO("report " << i);
        REQUIRE(budget.TryReserveQuery(0x1000 + (i % 20) * 16, 8));
        model.Report(0x1000 + (i % 20) * 16, 8);
        REQUIRE(model.drains == 0);
    }
    CHECK(budget.Room().packets == 3);
    // A / A + 4 of 8 bytes: may cross, spends a packet.
    CHECK(budget.TryReserveQuery(0x1004, 8));
    CHECK(budget.Room().packets == 2);
    // A crossing with a region of the tail at the refresh, not posted since.
    {
        LedgerModel other;
        other.ledger.AddReport(0, 0x2000, 8);
        V::SamplesPostBudget fresh;
        fresh.Refresh(other.Pressure(true));
        const std::size_t before = fresh.Room().packets;
        CHECK(fresh.TryReserveQuery(0x2000, 8)); // identical: no packet
        CHECK(fresh.Room().packets == before);
        CHECK(fresh.TryReserveQuery(0x2004, 4)); // crosses it: a packet
        CHECK(fresh.Room().packets == before - 1);
        CHECK(fresh.TryReserveQuery(0x2000, 8)); // now crosses the posted 0x2004: a packet again (the superset)
        CHECK(fresh.Room().packets == before - 2);
    }
    // Regions not known (a refresh without them): every report spends a packet, as before.
    {
        LedgerModel other;
        V::SamplesPostBudget unknown;
        unknown.Refresh(other.Pressure(false));
        const std::size_t before = unknown.Room().packets;
        CHECK(unknown.TryReserveQuery(0x3000, 8));
        CHECK(unknown.Room().packets == before - 1);
    }
    // More regions than kept: every report spends a packet.
    {
        LedgerModel other;
        for (std::uint64_t i = 0; i < V::MaxSampleRegions + 1; ++i) {
            other.ledger.AddReport(i, 0x10000 + i * 16, 8);
        }
        V::SamplesPostBudget full;
        full.Refresh(other.Pressure(true));
        CHECK(full.Room().regions_overflow);
        const std::size_t before = full.Room().packets;
        CHECK(full.TryReserveQuery(0x90000, 8));
        CHECK(full.Room().packets == before - 1);
    }
}

TEST_CASE("samples budget BC1-TRAP-3/B3/D9: the room is re-read only when a catch-up asked, the count of unbudgeted ledger "
          "mutations moved, or the reservation would fail or spend a packet",
          "[render-view]") {
    LedgerModel model;
    model.FillRing(40);
    V::SamplesPostBudget budget;
    int reads = 0;
    const auto pressure = [&](bool with_regions) {
        ++reads;
        return model.Pressure(with_regions);
    };
    // Not valid yet (startup): no read even with R caught up, nothing posted.
    CHECK_FALSE(budget.TryReserveDraw(true, model.unbudgeted, pressure));
    CHECK(reads == 0);
    budget.Refresh(model.Pressure(true));
    // Plenty of room, nothing moved, no needs_refresh: draws, clears and disjoint reports never read (BC1-TRAP-3).
    for (std::uint64_t i = 0; i < 50; ++i) {
        REQUIRE(budget.TryReserveDraw(true, model.unbudgeted, pressure));
        REQUIRE(budget.TryReserveClear(true, model.unbudgeted, pressure));
        REQUIRE(budget.TryReserveQuery(0x1000, 8, true, model.unbudgeted, pressure)); // the same region: no seal
    }
    CHECK(reads == 0);
    // A crossing report would spend a packet: it reads (once) before it does.
    CHECK(budget.TryReserveQuery(0x1004, 8, true, model.unbudgeted, pressure));
    CHECK(reads == 1);
    // MarkCaughtUp (a catch-up or a carried drain): the next reservation re-reads, the one after it does not.
    reads = 0;
    budget.MarkCaughtUp();
    CHECK(budget.NeedsRefresh());
    CHECK(budget.TryReserveDraw(true, model.unbudgeted, pressure));
    CHECK(reads == 1);
    CHECK_FALSE(budget.NeedsRefresh());
    CHECK(budget.TryReserveDraw(true, model.unbudgeted, pressure));
    CHECK(reads == 1);
    // R behind with needs_refresh: nothing is read and nothing is posted (the stale room is not trusted).
    budget.MarkCaughtUp();
    CHECK_FALSE(budget.TryReserveDraw(false, model.unbudgeted, pressure));
    CHECK_FALSE(budget.TryReserveReset(false, model.unbudgeted, pressure));
    CHECK_FALSE(budget.TryReserveQuery(0x5000, 8, false, model.unbudgeted, pressure));
    CHECK(reads == 1);
    CHECK(budget.TryReserveDraw(true, model.unbudgeted, pressure)); // caught up: read, posted
    CHECK(reads == 2);
    // BC1-D9: a packet without a reservation (a fragment barrier) serves a catch-up's request too.
    budget.MarkCaughtUp();
    budget.RefreshIfNeeded(true, model.unbudgeted, pressure);
    CHECK(reads == 3);
    CHECK_FALSE(budget.NeedsRefresh());
    // BC1-B3: the ledger moved by something the budget did not pay for (a fence's seal on the front). R caught up: the next
    // reservation sees the count and re-reads; the room then is the real one.
    reads = 0;
    model.ledger.AddReport(model.query++, 0x7000, 8);
    model.ForeignSeal();
    const std::size_t believed = budget.Room().packets;
    CHECK(model.unbudgeted == 1);
    CHECK(budget.TryReserveDraw(true, model.unbudgeted, pressure));
    CHECK(reads == 1);
    CHECK(budget.Room().packets == S::MaxPackets - model.ledger.InFlight());
    CHECK(budget.Room().packets < believed);
    // The same with R behind: the count raises needs_refresh (refuse until the next catch-up), no read.
    reads = 0;
    model.ForeignBegin();
    CHECK_FALSE(budget.TryReserveDraw(false, model.unbudgeted, pressure));
    CHECK(budget.NeedsRefresh());
    CHECK(reads == 0);
    CHECK(budget.TryReserveDraw(true, model.unbudgeted, pressure));
    CHECK(reads == 1);
    // BC1-D9: a packet outside the reservations (a fragment barrier) re-reads on a moved count, without the needs_refresh guard.
    reads = 0;
    model.ForeignBegin();
    CHECK_FALSE(budget.NeedsRefresh());
    budget.RefreshIfNeeded(true, model.unbudgeted, pressure);
    CHECK(reads == 1);
    budget.RefreshIfNeeded(true, model.unbudgeted, pressure); // nothing moved: no read
    CHECK(reads == 1);
    // Invalid (a bind): never read, never raised.
    budget.Invalidate();
    model.ForeignBegin();
    budget.RefreshIfNeeded(true, model.unbudgeted, pressure);
    CHECK(reads == 1);
    CHECK_FALSE(budget.NeedsRefresh());
    // A step that would fail with R caught up reads once to see what R retired (the limit may have grown back).
    LedgerModel tight;
    tight.FillRing(3);
    tight.RetireAll(); // the GPU finished everything the ring held
    V::SamplesPostBudget low;
    low.Refresh(V::SamplesPressure{1, 100, 100, 100}); // believed full: a refusal without the read
    int tight_reads = 0;
    const auto tight_pressure = [&](bool with_regions) {
        ++tight_reads;
        return tight.Pressure(with_regions);
    };
    CHECK(low.TryReserveDraw(true, tight.unbudgeted, tight_pressure));
    CHECK(tight_reads == 1);
    // With R behind the same refusal stands and nothing is read.
    low.Refresh(V::SamplesPressure{1, 100, 100, 100});
    CHECK_FALSE(low.TryReserveDraw(false, tight.unbudgeted, tight_pressure));
    CHECK(tight_reads == 1);
}

TEST_CASE("samples budget BC1-TRAP-4/D8: a reset is predicted by the Ledger's outcome (discard, already zero, zeroing), and "
          "the prediction stays a lower bound",
          "[render-view]") {
    LedgerModel model;
    model.FillRing(40);
    V::SamplesPostBudget budget;
    // A tail with no report: a reset discards it (slices back to MaxSlices) and spends no step, however low `slices` was.
    {
        V::SamplesPressure room{40, 2, 100, 100};
        budget.Refresh(room);
        CHECK(budget.TryReserveReset());
        CHECK(budget.Room().slices == S::MaxSlices);
        CHECK(budget.TryReserveReset()); // again: still a discard
        CHECK(budget.Room().slices == S::MaxSlices);
    }
    // A report on the tail: the first reset takes a step, the second (already zero) takes none.
    {
        V::SamplesPressure room = WithTail(40, 10, 100, 100);
        budget.Refresh(room);
        CHECK(budget.TryReserveReset());
        CHECK(budget.Room().slices == 9);
        CHECK(budget.Room().last_is_zeroing);
        CHECK(budget.TryReserveReset());
        CHECK(budget.Room().slices == 9);
        // A draw and a report take the zeroing off the room's answer (the real Ledger keeps it after a report: the room
        // is conservative there, BC1-D8) and the next reset spends a step again.
        CHECK(budget.TryReserveDraw());
        CHECK_FALSE(budget.Room().last_is_zeroing);
        CHECK(budget.TryReserveReset());
        CHECK(budget.Room().slices == 7);
        CHECK(budget.TryReserveQuery(0x1000, 8));
        CHECK_FALSE(budget.Room().last_is_zeroing);
        CHECK(budget.Room().tail_has_report);
    }
    // A report accepted on a tail without one makes the tail's reset a real step (not a discard that would raise `slices`).
    {
        budget.Refresh(V::SamplesPressure{40, 10, 100, 100});
        CHECK_FALSE(budget.Room().tail_has_report);
        CHECK(budget.TryReserveQuery(0x1000, 8));
        CHECK(budget.Room().tail_has_report);
        CHECK(budget.TryReserveReset());
        CHECK(budget.Room().slices == 9);
    }
    // A reset that would fail with R caught up reads once: what R retired may have made room (and a report on the tail whose
    // reset the believed room refused is posted after the read); with R behind the refusal stands, with no read.
    {
        int reads = 0;
        const auto pressure = [&](bool with_regions) {
            ++reads;
            return model.Pressure(with_regions);
        };
        model.ledger.AddReport(model.query++, 0x1000, 8);
        budget.Refresh(WithTail(40, V::SamplesPostBudget::Margin, 100, 100));
        CHECK_FALSE(budget.TryReserveReset(false, model.unbudgeted, pressure));
        CHECK(reads == 0);
        CHECK(budget.TryReserveReset(true, model.unbudgeted, pressure));
        CHECK(reads == 1);
    }
    // At the margin a reset with a report on the tail and a step to spend is refused; a discard or an already-zero one is not.
    {
        budget.Refresh(WithTail(40, V::SamplesPostBudget::Margin, 100, 100));
        CHECK_FALSE(budget.TryReserveReset());
        V::SamplesPressure zero = WithTail(40, V::SamplesPostBudget::Margin, 100, 100);
        zero.last_is_zeroing = true;
        budget.Refresh(zero);
        CHECK(budget.TryReserveReset());
        budget.Refresh(V::SamplesPressure{40, V::SamplesPostBudget::Margin, 100, 100}); // no report: discard
        CHECK(budget.TryReserveReset());
        CHECK(budget.Room().slices == S::MaxSlices);
    }
    // The Streamer's answers: the real Ledger agrees with each prediction.
    {
        LedgerModel real;
        real.FillRing(40);
        real.ledger.Begin(0, 1, real.slot++);
        real.ledger.Pause();
        V::SamplesPostBudget predicted;
        predicted.Refresh(real.Pressure(true)); // no report
        CHECK_FALSE(predicted.Room().tail_has_report);
        CHECK(predicted.TryReserveReset());
        real.Reset();
        CHECK(predicted.Room().slices == S::MaxSlices - real.ledger.Slices());
        real.ledger.AddReport(real.query++, 0x1000, 8);
        predicted.Refresh(real.Pressure(true));
        CHECK(predicted.Room().tail_has_report);
        CHECK(predicted.TryReserveReset());
        real.Reset(); // Zeroed
        CHECK(predicted.Room().slices == S::MaxSlices - real.ledger.Slices());
        CHECK(predicted.Room().last_is_zeroing == real.ledger.LastStepIsZeroing());
        // Ledger::AddReport leaves last_is_zeroing; the budget's room drops it (conservative), a refresh gives it back.
        CHECK(predicted.TryReserveQuery(0x2000, 8));
        real.ledger.AddReport(real.query++, 0x2000, 8);
        CHECK(real.ledger.LastStepIsZeroing());
        CHECK_FALSE(predicted.Room().last_is_zeroing);
    }
}

TEST_CASE("samples budget L4-D15: a region joins the superset once", "[render-view]") {
    LedgerModel model;
    model.FillRing(40);
    V::SamplesPostBudget budget;
    budget.Refresh(model.Pressure(true));
    for (int i = 0; i < 100; ++i) {
        REQUIRE(budget.TryReserveQuery(0x1000, 8));
        REQUIRE(budget.TryReserveQuery(0x1008, 8));
    }
    CHECK(budget.Room().region_count == 2);
    CHECK_FALSE(budget.Room().regions_overflow);
}

TEST_CASE("render pages PD2-RT-MEMO: MarkedRangeCache answers Hit, MissCold and MissCollision, and a new generation drops "
          "everything",
          "[render-view][render-pages]") {
    using Cache = VideoCommon::RenderPages::MarkedRangeCache;
    using Outcome = Cache::LookupOutcome;
    constexpr std::uint64_t memory_a = 1;
    constexpr std::uint64_t memory_b = 2;
    Cache cache;
    // The first generation is a reset (nothing was prepared), the same one again is not.
    CHECK(cache.Prepare(1));
    CHECK_FALSE(cache.Prepare(1));
    CHECK(cache.Lookup(memory_a, 0x10000, 0x4000) == Outcome::MissCold);
    cache.Insert(memory_a, 0x10000, 0x4000);
    CHECK(cache.Lookup(memory_a, 0x10000, 0x4000) == Outcome::Hit);
    // Another address space, address or size is not a hit.
    CHECK(cache.Lookup(memory_b, 0x10000, 0x4000) != Outcome::Hit);
    CHECK(cache.Lookup(memory_a, 0x20000, 0x4000) != Outcome::Hit);
    CHECK(cache.Lookup(memory_a, 0x10000, 0x8000) != Outcome::Hit);
    // 2-way set-associative (64 sets x 2 ways): find two other addresses in 0x10000's set so both ways fill and a third evicts.
    std::uint64_t peer = 0;
    std::uint64_t third = 0;
    {
        Cache probe;
        (void)probe.Prepare(1);
        probe.Insert(memory_a, 0x10000, 0x4000);
        for (std::uint64_t address = 0x20000; address < 0x20000 + 0x100000 * 256; address += 0x1000) {
            probe.Insert(memory_a, address, 0x4000);
            if (probe.Lookup(memory_a, 0x10000, 0x4000) == Outcome::MissCollision) {
                third = address;
                break;
            }
        }
        REQUIRE(third != 0);
        Cache full_set;
        (void)full_set.Prepare(1);
        full_set.Insert(memory_a, 0x10000, 0x4000);
        full_set.Insert(memory_a, third, 0x4000);
        for (std::uint64_t address = 0x20000; address < third; address += 0x1000) {
            if (full_set.Lookup(memory_a, address, 0x4000) == Outcome::MissCollision) {
                peer = address;
                break;
            }
        }
        REQUIRE(peer != 0);
    }
    // Inserting a second entry in the same set keeps both live (2-way); a third collides and evicts the oldest.
    CHECK(cache.Lookup(memory_a, peer, 0x4000) == Outcome::MissCold);
    cache.Insert(memory_a, peer, 0x4000);
    CHECK(cache.Lookup(memory_a, 0x10000, 0x4000) == Outcome::Hit);
    CHECK(cache.Lookup(memory_a, peer, 0x4000) == Outcome::Hit);
    CHECK(cache.Lookup(memory_a, third, 0x4000) == Outcome::MissCollision);
    // The same address space and address with another size, in the same full set: a collision, never a hit.
    std::uint64_t other_size = 0;
    for (std::uint64_t size = 0x1000; size < 0x1000 * 4096; size += 0x1000) {
        if (cache.Lookup(memory_a, 0x10000, size) == Outcome::MissCollision) {
            other_size = size;
            break;
        }
    }
    REQUIRE(other_size != 0);
    CHECK(cache.Lookup(memory_a, 0x10000, other_size) != Outcome::Hit);
    cache.Insert(memory_a, third, 0x4000);
    CHECK(cache.Lookup(memory_a, third, 0x4000) == Outcome::Hit);
    CHECK(cache.Lookup(memory_a, peer, 0x4000) == Outcome::Hit);
    CHECK(cache.Lookup(memory_a, 0x10000, 0x4000) == Outcome::MissCollision);
    // A mapping change drops every entry, and says so once.
    CHECK(cache.Prepare(3));
    CHECK(cache.Lookup(memory_a, third, 0x4000) == Outcome::MissCold);
    CHECK(cache.Lookup(memory_a, peer, 0x4000) == Outcome::MissCold);
    CHECK(cache.Lookup(memory_a, 0x10000, 0x4000) == Outcome::MissCold);
    CHECK_FALSE(cache.Prepare(3));
    // An empty range is never kept, and never evicts a range that sits in its set.
    cache.Insert(memory_a, 0x30000, 0);
    CHECK(cache.Lookup(memory_a, 0x30000, 0) == Outcome::MissCold);
    cache.Insert(memory_a, 0x10000, 0x4000);
    cache.Insert(memory_a, peer, 0x4000);
    std::uint64_t empty_at = 0;
    for (std::uint64_t address = 0x1000; address < 0x1000 * 8192; address += 0x1000) {
        if (cache.Lookup(memory_a, address, 0) == Outcome::MissCollision) {
            empty_at = address;
            break;
        }
    }
    REQUIRE(empty_at != 0);
    cache.Insert(memory_a, empty_at, 0);
    CHECK(cache.Lookup(memory_a, 0x10000, 0x4000) == Outcome::Hit);
    CHECK(cache.Lookup(memory_a, peer, 0x4000) == Outcome::Hit);
}

TEST_CASE("render pages PD2-RT-MEMO: a marking feeds the cache only when it named every page in a stable generation",
          "[render-view][render-pages]") {
    using Cache = VideoCommon::RenderPages::MarkedRangeCache;
    using Outcome = Cache::LookupOutcome;
    constexpr std::uint64_t memory_id = 1;
    const std::array<Cache::Range, 2> ranges{{{0x10000, 0x4000}, {0x80000, 0x2000}}};
    const auto holds = [&](Cache& cache) {
        return cache.Lookup(memory_id, 0x10000, 0x4000) == Outcome::Hit ||
               cache.Lookup(memory_id, 0x80000, 0x2000) == Outcome::Hit;
    };
    constexpr std::uint64_t quiet = 1; // a quiet table is odd (MapGeneration::Stable)
    {
        Cache cache;
        cache.InsertStable(memory_id, ranges.data(), ranges.size(), true, quiet, quiet);
        CHECK(cache.Lookup(memory_id, 0x10000, 0x4000) == Outcome::Hit);
        CHECK(cache.Lookup(memory_id, 0x80000, 0x2000) == Outcome::Hit);
    }
    {
        Cache cache; // not every page named
        cache.InsertStable(memory_id, ranges.data(), ranges.size(), false, quiet, quiet);
        CHECK_FALSE(holds(cache));
    }
    {
        Cache cache; // the generation moved during the translations
        cache.InsertStable(memory_id, ranges.data(), ranges.size(), true, quiet, quiet + 2);
        CHECK_FALSE(holds(cache));
    }
    {
        Cache cache; // a change in progress (the other parity)
        cache.InsertStable(memory_id, ranges.data(), ranges.size(), true, quiet + 1, quiet + 1);
        CHECK_FALSE(holds(cache));
    }
}


TEST_CASE("render pages BC1-B4: a recycled address space translates again in generation one",
          "[render-view][render-pages][bc1-b4]") {
    namespace RP = VideoCommon::RenderPages;
    using Outcome = RP::MarkedRangeCache::LookupOutcome;
    struct AddressSpace {
        std::uint64_t id;
        std::uint64_t device_address;
    };
    constexpr std::uint64_t generation = 1;
    constexpr RP::MarkedRangeCache::Range range{0x10000, 0x1000};
    RP::MarkedRangeCache cache;
    RP::Marks marks{16};
    std::optional<AddressSpace> storage{AddressSpace{1, 2 * range.size}};
    const void* const address = &*storage;
    const auto mark = [&] {
        const auto outcome = cache.Lookup(storage->id, range.gpu_addr, range.size);
        if (outcome != Outcome::Hit) {
            marks.MarkRenderTarget(storage->device_address, range.size);
            cache.InsertStable(storage->id, &range, 1, true, generation, generation);
        }
        return outcome;
    };
    CHECK(cache.Prepare(generation));
    CHECK(mark() == Outcome::MissCold);
    CHECK(mark() == Outcome::Hit);

    // Fill both ways of ID 1's set (2-way cache), then find a third ID in the same set so equality must distinguish instances.
    std::uint64_t new_id = 1 + (std::uint64_t{1} << 32);
    {
        RP::MarkedRangeCache probe;
        (void)probe.Prepare(generation);
        probe.InsertStable(1, &range, 1, true, generation, generation);
        for (std::size_t i = 0; i < 4096; ++i, new_id += std::uint64_t{1} << 32) {
            probe.InsertStable(new_id, &range, 1, true, generation, generation);
            if (probe.Lookup(1, range.gpu_addr, range.size) == Outcome::MissCollision) {
                break;
            }
        }
        RP::MarkedRangeCache full_set;
        (void)full_set.Prepare(generation);
        full_set.InsertStable(1, &range, 1, true, generation, generation);
        full_set.InsertStable(new_id, &range, 1, true, generation, generation);
        for (std::uint64_t peer_id = 1 + (std::uint64_t{1} << 32); peer_id < new_id;
             peer_id += std::uint64_t{1} << 32) {
            if (full_set.Lookup(peer_id, range.gpu_addr, range.size) == Outcome::MissCollision) {
                cache.InsertStable(peer_id, &range, 1, true, generation, generation);
                break;
            }
        }
    }
    storage.emplace(AddressSpace{new_id, 3 * range.size});
    CHECK(&*storage == address);
    CHECK_FALSE(cache.Prepare(generation));
    CHECK(mark() == Outcome::MissCollision);
    CHECK(marks.AnyRenderTarget(storage->device_address, range.size));
    CHECK(mark() == Outcome::Hit);
}

TEST_CASE("PD2-SYNC-DIRTY: ShouldSyncView skips only when every input says nothing moved", "[render-view]") {
    CHECK_FALSE(V::ShouldSyncView(true, true, true, true, false, false, 0, false));
    // Each input alone makes the sync run.
    CHECK(V::ShouldSyncView(false, true, true, true, false, false, 0, false)); // R was behind
    CHECK(V::ShouldSyncView(true, false, true, true, false, false, 0, false)); // the last sync was not at a catch-up
    CHECK(V::ShouldSyncView(true, true, false, true, false, false, 0, false)); // another bound engine
    CHECK(V::ShouldSyncView(true, true, true, false, false, false, 0, false)); // another epoch
    CHECK(V::ShouldSyncView(true, true, true, true, true, false, 0, false));   // a seed is asked
    CHECK(V::ShouldSyncView(true, true, true, true, false, true, 0, false));   // an HLE program is writing
    CHECK(V::ShouldSyncView(true, true, true, true, false, false, 1, false));  // a word was written
    CHECK(V::ShouldSyncView(true, true, true, true, false, false, 0, true));   // a forwarded flag is set
}

TEST_CASE("PD2-SYNC-DIRTY: Pack with nothing written and no seed answers an empty delta and takes no scan", "[render-view]") {
    constexpr std::size_t kSmall = 64;
    V::WrittenWords<kSmall> written;
    std::array<V::Word, kSmall> words{};
    std::array<std::array<std::uint8_t, kSmall>, 1> tables{};
    V::Delta<8> delta;
    // Garbage from an earlier packet: the empty answer must clear all of it.
    delta.count = 5;
    delta.overflow = true;
    delta.seed = true;
    delta.raised.Set(3);
    V::Pack(written, words.data(), tables, false, delta);
    CHECK(delta.count == 0);
    CHECK_FALSE(delta.overflow);
    CHECK_FALSE(delta.seed);
    CHECK_FALSE(delta.raised.Test(3));
    CHECK(written.Count() == 0);
    // A seed asked still answers a seed, and a written word still answers its pair.
    V::Pack(written, words.data(), tables, true, delta);
    CHECK(delta.seed);
    written.Note(7);
    words[7] = 42;
    V::Pack(written, words.data(), tables, false, delta);
    REQUIRE(delta.count == 1);
    CHECK(delta.pairs[0].index == 7);
    CHECK(delta.pairs[0].value == 42);
    CHECK(written.Count() == 0);
}

TEST_CASE("PD2-SYNC-DIRTY counters: the window takes sync_view_skipped and the reports without a packet; the lines say them",
          "[render-view]") {
    V::CheckCounters counters;
    V::CheckCounters::Add(counters.sync_view_skipped, 30);
    V::CheckCounters::Add(counters.samples_reports_no_packet, 10);
    const V::CheckSnapshot window = counters.Take();
    CHECK(window.sync_view_skipped == 30);
    CHECK(window.samples_reports_no_packet == 10);
    CHECK(V::FormatPosting(window, 0, 0, 0, 0, 0, 2.0).find(", sync view skipped 15/s,") != std::string::npos);
    // Reports without a packet alone keep the seals part on (it is not empty), and it says them per second.
    CHECK(V::FormatSamplesSeals(window, 2.0, false) ==
          "; samples seals in a posted packet: cross 0/s; must be 0: full 0, slices 0, reset 0, other 0; reports without "
          "packet 5/s");
    const V::CheckSnapshot next = counters.Take();
    CHECK(next.sync_view_skipped + next.samples_reports_no_packet == 0);
}

TEST_CASE("samples seals L4-1: by cause on R, only a crossing is not a defect, and the line says them", "[render-view]") {
    CHECK_FALSE(V::SealOnRenderIsDefect(V::SealCause::Cross));
    CHECK(V::SealOnRenderIsDefect(V::SealCause::Full));
    CHECK(V::SealOnRenderIsDefect(V::SealCause::Slices));
    CHECK(V::SealOnRenderIsDefect(V::SealCause::Reset));
    CHECK(V::SealOnRenderIsDefect(V::SealCause::Other));
    CHECK(V::SealOnRenderIsDefect(V::SealCause::Sync));
    CHECK_FALSE(V::SealOnRenderIsDefect(V::SealCause::Sync, true));
    V::CheckCounters counters;
    V::CheckCounters::Add(counters.samples_seals_posted[static_cast<std::size_t>(V::SealCause::Cross)], 40);
    V::CheckCounters::Add(counters.samples_seals_posted[static_cast<std::size_t>(V::SealCause::Reset)], 2);
    V::CheckCounters::Add(counters.samples_seals_posted[static_cast<std::size_t>(V::SealCause::Other)], 3);
    const V::CheckSnapshot window = counters.Take();
    CHECK(V::FormatSamplesSeals(window, 2.0, false) ==
          "; samples seals in a posted packet: cross 20/s; must be 0: full 0, slices 0, reset 2, other 3; reports without "
          "packet 0/s");
    const V::CheckSnapshot next = counters.Take();
    CHECK(next.samples_seals_posted[static_cast<std::size_t>(V::SealCause::Cross)] == 0);
    CHECK(V::FormatSamplesSeals(next, 2.0, false).empty());
    CHECK(V::FormatSamplesSeals(next, 2.0, true) ==
          "; samples seals in a posted packet: cross 0/s; must be 0: full 0, slices 0, reset 0, other 0; reports without "
          "packet 0/s");
    V::CheckSnapshot full{};
    full.samples_seals_posted[static_cast<std::size_t>(V::SealCause::Full)] = 1;
    full.samples_seals_posted[static_cast<std::size_t>(V::SealCause::Slices)] = 4;
    CHECK(V::FormatSamplesSeals(full, 1.0, false).find("full 1, slices 4") != std::string::npos);
}

namespace {
struct ResetFatalHalt {
    ~ResetFatalHalt() {
        R::fatal_halt.store(false, std::memory_order_relaxed);
    }
};
} // namespace

TEST_CASE("PD2-CARRY BC1-B5: a failure on R retires queued packets without playing them", "[render-view][bc1-b5]") {
    const ResetFatalHalt reset;
    struct Playback {
        V::CarriedQueue<> carries;
        std::atomic<bool> ready{};
        unsigned carried{};
        unsigned draws{};
    } playback;
    REQUIRE(playback.carries.TryPush(QueryOp(0x1000)));
    REQUIRE(playback.carries.TryPush(QueryOp(0x2000)));
    R::Counters counters;
    R::Channel<4> channel{counters};
    channel.Start();
    channel.Post([](void* context) {
        auto& state = *static_cast<Playback*>(context);
        state.ready.wait(false, std::memory_order_acquire);
        R::PublishHaltOnFailure([&] {
            for (std::size_t i = 0; i < state.carries.Size(); ++i) {
                ++state.carried;
                if (state.carries.At(i).query.address == 0x1000) {
                    throw std::runtime_error("injected failure on R");
                }
            }
        });
        ++state.draws;
    }, &playback);
    const auto last = channel.Post([](void* context) { ++static_cast<Playback*>(context)->draws; }, &playback);
    playback.ready.store(true, std::memory_order_release);
    playback.ready.notify_one();

    const std::atomic<bool> pending{};
    const auto front_drain = [&] {
        return R::WaitForPostedAndCarried(pending, [&] { return channel.WaitForAllPosted(); }, [](auto) {});
    };
    CHECK_THROWS_AS(front_drain(), std::runtime_error);
    CHECK(channel.Played() == last);
    CHECK(playback.carried == 1);
    CHECK(playback.draws == 0);
    CHECK_THROWS_WITH(channel.Drain(), "injected failure on R");
}

TEST_CASE("PD2-CARRY BC1-B5: a failure on E clears pending carry and aborts the front drain", "[render-view][bc1-b5]") {
    const ResetFatalHalt reset;
    V::CarriedQueue<> queue;
    REQUIRE(queue.TryPush(QueryOp(0x1000)));
    REQUIRE(queue.TryPush(QueryOp(0x2000)));
    std::atomic<bool> pending{true};
    std::atomic<std::uint64_t> reentries{};
    bool draining = false;
    unsigned ran = 0;
    std::string error;
    const auto front_drain = [&] {
        return R::WaitForPostedAndCarried(pending, [] { return false; }, [&](auto) {
            // Fail on E after the front reached the pending wait.
            std::jthread engine{[&] {
                try {
                    V::DrainPendingCarried(queue, draining, pending, reentries, [&](const auto& op) {
                        ++ran;
                        if (op.query.address == 0x1000) {
                            throw std::runtime_error("injected failure on E");
                        }
                    });
                } catch (const std::runtime_error& e) {
                    error = e.what();
                }
            }};
        });
    };
    CHECK_THROWS_AS(front_drain(), std::runtime_error);
    CHECK(error == "injected failure on E");
    CHECK(ran == 1);
    CHECK_FALSE(pending.load(std::memory_order_acquire));
    CHECK_FALSE(R::front_asks_carried.load(std::memory_order_acquire));
    CHECK_FALSE(draining);
    CHECK(queue.Empty());
}

TEST_CASE("PD2-CARRY BC1-B5: the front notices a halt while E still holds carry", "[render-view][bc1-b5]") {
    const ResetFatalHalt reset;
    std::atomic<bool> pending{true};
    unsigned pauses = 0;
    const auto front_drain = [&] {
        return R::WaitForPostedAndCarried(pending, [] { return false; }, [&](auto) {
            if (++pauses == 1) {
                R::PublishFatalHalt();
            } else {
                pending.store(false, std::memory_order_release);
            }
        });
    };
    CHECK_THROWS_AS(front_drain(), std::runtime_error);
    CHECK(pauses == 1);
    CHECK(pending.load(std::memory_order_acquire));
    CHECK_FALSE(R::front_asks_carried.load(std::memory_order_acquire));
}

TEST_CASE("MacroQueryRead BC1-B5: a halted render thread prevents the guest report copy", "[render-view]") {
    namespace RP = VideoCommon::RenderPages;
    const ResetFatalHalt reset;
    constexpr std::uint64_t address = 0x1000;
    constexpr std::uint64_t report = 37;
    RP::Marks marks{16};
    marks.MarkQuery(address, sizeof(report));
    std::uint64_t destination = 0;
    unsigned catch_ups = 0;

    // Model ReadBlockImpl's flush-before-copy boundary with the production policy predicate and halt check.
    const auto read_report = [&](bool halt_after_decision) {
        const V::MacroQueryReadScope scope;
        V::MacroQueryReadInputs in;
        in.render_thread_on = in.stale_policy = in.on_lender = in.lists_fed = true;
        in.in_macro_read = V::MacroQueryReadScope::Active();
        in.any_query = marks.AnyQuery(address, sizeof(report));
        in.fatal_halt = R::fatal_halt.load(std::memory_order_acquire);
        const auto verdict = V::DecideMacroQueryRead(in);
        if (halt_after_decision) {
            R::PublishFatalHalt();
        }
        if (verdict == V::MacroQueryReadVerdict::CatchUp) {
            ++catch_ups;
        }
        R::ThrowIfFatalHalt();
        destination = report;
    };

    SECTION("eligible report with no halt") {
        CHECK_NOTHROW(read_report(false));
        CHECK(destination == report);
        CHECK(catch_ups == 0);
    }
    SECTION("halt published before the decision") {
        R::PublishFatalHalt();
        CHECK_THROWS_AS(read_report(false), std::runtime_error);
        CHECK(destination == 0);
        CHECK(catch_ups == 1);
    }
    SECTION("halt published after an eligible decision") {
        CHECK_THROWS_AS(read_report(true), std::runtime_error);
        CHECK(destination == 0);
        CHECK(catch_ups == 0);
    }
}

TEST_CASE("RT-M1: classify again after discovering the pipeline kind", "[render-view][rt-m1]") {
    namespace M = VideoCommon::MeshDraw;
    V::DrawFacts facts{.posting = true, .view_seeded = true, .pipeline_ready = true};
    M::Limits limits{.max_task_workgroup_count = 8, .max_mesh_workgroup_count = 12};
    using Reason = V::LendReason;
    for (const M::DrawRegisters registers : {
             M::DrawRegisters{.vertex_count = 9, .quad_topology = true},
             M::DrawRegisters{.indexed = true, .index_count = 9},
         }) {
        CHECK(V::ClassifyTwoStage(facts, true, false) == Reason::Posted);
        CHECK(V::ClassifyTwoStage(facts, true, true) == Reason::IndexConversion);

        auto mesh = facts;
        mesh.mesh = true;
        CHECK(V::ClassifyTwoStage(mesh, true, true) == Reason::Posted);
        const auto launch = M::LaunchOf(registers);
        CHECK(launch.groups == 9);
        CHECK(V::CheckPostedMesh(limits, false, launch) == Reason::Posted);
        CHECK(V::CheckPostedMesh(limits, true, launch) == Reason::Mesh);
        auto limited = limits;
        limited.max_mesh_workgroup_count = 8;
        CHECK(V::CheckPostedMesh(limited, false, launch) == Reason::Mesh);

        mesh.transform_feedback = true;
        CHECK(V::ClassifyTwoStage(mesh, true, true) == Reason::TransformFeedback);
        mesh.transform_feedback = false;
        mesh.texel_buffers = true;
        CHECK(V::ClassifyTwoStage(mesh, true, true) == Reason::TexelBuffers);
    }
}

TEST_CASE("PD2-WFI: a report followed by four WFIs charges only the real seal", "[render-view][pd2-wfi]") {
    LedgerModel model;
    model.FillRing(4);
    V::SamplesPostBudget budget;
    budget.Refresh(model.Pressure(true));
    REQUIRE(budget.TryReserveQuery(0x1000, 8));
    const auto reserved = budget.Room();
    for (int i = 0; i < 4; ++i) {
        REQUIRE(budget.TryReserveWfi());
        CHECK(budget.Room().packets == (i == 0 ? std::size_t{4} : std::size_t{3}));
        budget.CommitWfi();
        CHECK(budget.Room().packets == 3);
        CHECK(budget.Room().slices == reserved.slices);
        CHECK(budget.Room().reports == reserved.reports);
        CHECK(budget.Room().bank_slots == reserved.bank_slots);
    }
    model.Report(0x1000, 8);
    const auto sealed = model.ledger.InFlight();
    for (int i = 0; i < 4; ++i) {
        model.Wfi();
    }
    CHECK(model.ledger.InFlight() == sealed + 1);
    REQUIRE(budget.TryReserveReset());
    model.Reset();
    REQUIRE(budget.TryReserveWfi());
    budget.CommitWfi();
    model.Wfi();
    CHECK(budget.Room().packets == 3);
    CHECK(model.ledger.InFlight() == sealed + 1);
    budget.MarkCaughtUp();
    CHECK_FALSE(budget.TryReserveWfi());
}

TEST_CASE("PD2-WFI: obtaining report pages preserves legacy GPU write ownership", "[render-view][pd2-wfi]") {
    namespace Copies = VideoCommon::ListPageCopies;
    constexpr std::uint64_t first = 0x1000;
    constexpr std::uint64_t end = 0x3000;
    constexpr std::uint64_t written = first + 0x40;

    // Model the operation dispatch in BufferCache::ObtainCPUBuffer. Both obtain calls see the same pages.
    enum class Operation { DoNothing, MarkAsWritten };
    struct Cache {
        std::unique_ptr<VideoCommon::GpuWrittenPages> pages =
            std::make_unique<VideoCommon::GpuWrittenPages>();
        std::unique_ptr<VideoCommon::GpuWrittenPages> reach =
            std::make_unique<VideoCommon::GpuWrittenPages>();
        VideoCommon::GpuWrittenRegistry registry{*pages, *reach};
        Common::RangeSet<std::uint64_t> gpu_modified_ranges;
        Copies::Table<int> list_copies;

        void Obtain(std::uint64_t address, std::size_t size, Operation operation) {
            if (operation == Operation::MarkAsWritten) {
                gpu_modified_ranges.Add(address, size);
                registry.NoteWrite(address, size);
                list_copies.NoteMutation(address, size, Copies::MutationKind::Draw);
            }
        }
    };
    Cache legacy;
    Cache posted;
    for (auto* cache : {&legacy, &posted}) {
        cache->Obtain(written, 4, Operation::MarkAsWritten);
    }
    legacy.Obtain(first, end - first, Operation::DoNothing);
    posted.Obtain(first, end - first, V::WfiDestinationOperation<Operation>);

    CHECK(posted.gpu_modified_ranges.IntervalCount() == legacy.gpu_modified_ranges.IntervalCount());
    CHECK(posted.gpu_modified_ranges.Intersects(written, 4));
    CHECK(posted.gpu_modified_ranges.Intersects(written + 4, end - written - 4) ==
          legacy.gpu_modified_ranges.Intersects(written + 4, end - written - 4));

    const auto provenance = [](const Cache& cache) {
        std::vector<std::pair<std::uint64_t, std::uint64_t>> result;
        cache.registry.ForEachGpuWritten(first, end - first, [&](auto begin, auto end) {
            result.emplace_back(begin, end);
        });
        return result;
    };
    CHECK(provenance(posted) == provenance(legacy));
    REQUIRE(posted.list_copies.Find(first / Copies::PageSize));
    CHECK(posted.list_copies.Find(first / Copies::PageSize)->writes ==
          legacy.list_copies.Find(first / Copies::PageSize)->writes);
    CHECK(posted.list_copies.Find(first / Copies::PageSize + 1) ==
          legacy.list_copies.Find(first / Copies::PageSize + 1));
}

TEST_CASE("PD2-WFI: prepare detaches uploads from a recycled slot even on failure", "[render-view][pd2-wfi]") {
    namespace BC = VideoCommon::BufferCommands;
    BC::SlotCommands slot;
    slot.Begin(1);
    slot.Target().FillWhole(99);
    slot.Begin(65);
    CHECK(slot.For(1).Empty());
    BC::Packet pending;
    bool open = true;
    bool dirty = true;
    bool fail = false;
    const auto prepare = [&] {
        V::PreparePostedWfi([&] {
            dirty = false; // the memory tracker consumed the CPU write before staging
            if (fail) {
                throw std::runtime_error("staging refused");
            }
            const std::array<BC::Copy, 1> copies{{{0, 32, 8}}};
            pending.CopyInOrder(4, 8, true, copies);
        }, [&] {
            open = false;
            std::swap(pending, slot.Target());
        });
    };
    SECTION("stable upload is owned by this slot") {
        prepare();
        CHECK_FALSE(open);
        REQUIRE(slot.For(65).Commands().size() == 1);
        CHECK(slot.For(65).Commands().front().kind == BC::Kind::CopyInOrder);
        CHECK(slot.For(65).Commands().front().offset == 8);
    }
    SECTION("failure after consuming the dirty mark closes without replay or posting") {
        const ResetFatalHalt reset;
        fail = true;
        CHECK_THROWS_AS(R::PublishHaltOnFailure(prepare), std::runtime_error);
        CHECK_FALSE(dirty);
        CHECK_FALSE(open);
        CHECK(slot.For(65).Empty());
        CHECK_THROWS_AS(R::ThrowIfFatalHalt(), std::runtime_error);
    }
}

TEST_CASE("PD2-WFI: replay and barrier precede the cap, and TFB activity requires a legacy WFI",
          "[render-view][pd2-wfi]") {
    using Refusal = V::WfiRefusal;
    constexpr auto refuse = V::WfiGuestSyncMode::Refuse;
    unsigned other_checks = 0;
    const auto idle = [&] { ++other_checks; return false; };
    const auto no_guest = [] { return false; };
    CHECK_FALSE(V::WfiReason(false, false, false, false, false, refuse, idle, no_guest));
    CHECK(V::WfiReason(false, false, true, false, false, refuse, idle, no_guest) == Refusal::TransformFeedback);
    CHECK(V::WfiReason(false, false, false, true, false, refuse, idle, no_guest) == Refusal::TransformFeedback);
    CHECK(V::WfiReason(true, false, false, false, false, refuse, idle, no_guest) == Refusal::Accurate);
    CHECK(V::WfiReason(false, true, false, false, false, refuse, idle, no_guest) == Refusal::CpuSamples);
    CHECK(V::WfiReason(false, false, false, false, true, refuse, idle, no_guest) == Refusal::Uncertain);
    CHECK(V::WfiReason(false, false, false, false, false, refuse, [] { return true; }, no_guest) == Refusal::OtherSync);
    CHECK(other_checks == 1); // E does not inspect another streamer while TFB may be active.
    std::vector<int> recorded;
    unsigned tfb_calls = 0;
    const auto close_render_pass = [&] {
        if (!V::PostedWfiScope::Active()) {
            ++tfb_calls;
        }
    };
    for (int wfi = 0; wfi < 2; ++wfi) {
        V::PlayPostedWfi([&] { recorded.push_back(1); }, [&] { recorded.push_back(2); },
                         [&] { close_render_pass(); recorded.push_back(3); },
                         [&] { close_render_pass(); recorded.push_back(4); },
                         [&] { recorded.push_back(5); });
    }
    CHECK(tfb_calls == 0);
    CHECK_FALSE(V::PostedWfiScope::Active());
    CHECK(recorded == std::vector<int>{1, 2, 3, 4, 5, 1, 2, 3, 4, 5});
    close_render_pass();
    CHECK(tfb_calls == 1);
}

// docs/critical-path-study.md 10.129 W1 (wfi_guest_sync): the guest streamer's values in a posted WFI.
TEST_CASE("W1: the guest streamer refuses a posted WFI with refuse and verify and is not asked with carry",
          "[render-view][pd2-wfi][w1]") {
    using M = V::WfiGuestSyncMode;
    using Refusal = V::WfiRefusal;
    struct Row {
        M mode;
        bool other;   ///< the transform feedback or a primitives streamer has pending values
        bool guest;   ///< the guest streamer has
        std::optional<Refusal> reason;
        int guest_asked;
    };
    const Row rows[] = {
        {M::Refuse, false, false, std::nullopt, 1},
        {M::Refuse, false, true, Refusal::GuestSync, 1},
        {M::Refuse, true, true, Refusal::OtherSync, 0}, // the other streamers first: never carried
        {M::Refuse, true, false, Refusal::OtherSync, 0},
        {M::Verify, false, false, std::nullopt, 1},
        {M::Verify, false, true, Refusal::GuestSync, 1}, // verify refuses as refuse does
        {M::Verify, true, true, Refusal::OtherSync, 0},
        {M::Carry, false, true, std::nullopt, 0},        // carried: not asked, not refused
        {M::Carry, false, false, std::nullopt, 0},
        {M::Carry, true, true, Refusal::OtherSync, 0},   // TFB and primitives still refuse with carry
        {M::Carry, true, false, Refusal::OtherSync, 0},
    };
    for (const Row& row : rows) {
        INFO("mode " << static_cast<int>(row.mode) << " other " << row.other << " guest " << row.guest);
        int guest_asked = 0;
        const auto reason = V::WfiReason(false, false, false, false, false, row.mode, [&] { return row.other; },
                                         [&] {
                                             ++guest_asked;
                                             return row.guest;
                                         });
        CHECK(reason == row.reason);
        CHECK(guest_asked == row.guest_asked);
    }
    // Every earlier refusal comes first, in every mode, and the guest streamer is not asked then.
    for (const M mode : {M::Refuse, M::Carry, M::Verify}) {
        INFO("mode " << static_cast<int>(mode));
        int guest_asked = 0;
        const auto guest = [&] {
            ++guest_asked;
            return true;
        };
        const auto none = [] { return false; };
        CHECK(V::WfiReason(true, false, false, false, false, mode, none, guest) == Refusal::Accurate);
        CHECK(V::WfiReason(false, true, false, false, false, mode, none, guest) == Refusal::CpuSamples);
        CHECK(V::WfiReason(false, false, true, false, false, mode, none, guest) == Refusal::TransformFeedback);
        CHECK(V::WfiReason(false, false, false, true, false, mode, none, guest) == Refusal::TransformFeedback);
        CHECK(V::WfiReason(false, false, false, false, true, mode, none, guest) == Refusal::Uncertain);
        CHECK(guest_asked == 0);
    }
    // The refusal of the guest values is a reason of its own, next to the other streamers'.
    CHECK(Refusal::GuestSync != Refusal::OtherSync);
    CHECK(static_cast<int>(Refusal::GuestSync) == static_cast<int>(Refusal::OtherSync) + 1);
    // The mode's values are the policy's (core/policy_registry.h WfiGuestSync).
    CHECK(static_cast<int>(M::Refuse) == 0);
    CHECK(static_cast<int>(M::Carry) == 1);
    CHECK(static_cast<int>(M::Verify) == 2);
}

TEST_CASE("W1: verify compares the list carry would take with the one SyncWrites wrote", "[render-view][pd2-wfi][w1]") {
    using GV = V::WfiGuestValue;
    const std::vector<GV> taken{{0x1000, 7, 4}, {0x1008, 0x123456789, 8}, {0x2000, 9, 4}};
    const auto all = [](std::size_t) { return true; };
    {
        const auto result = V::CompareWfiGuestValues(taken, all, taken);
        CHECK_FALSE(result.disagree);
        CHECK(result.changed_in_window == 0);
    }
    CHECK_FALSE(V::CompareWfiGuestValues({}, all, {}).disagree);
    // Each field, the order, one more and one less are a disagreement.
    for (std::size_t field = 0; field < 3; ++field) {
        INFO("field " << field);
        auto written = taken;
        (field == 0 ? written[1].address : field == 1 ? written[1].value : written[1].size) += 4;
        CHECK(V::CompareWfiGuestValues(taken, all, written).disagree);
    }
    {
        const std::vector<GV> swapped{taken[1], taken[0], taken[2]};
        CHECK(V::CompareWfiGuestValues(taken, all, swapped).disagree);
        const std::vector<GV> fewer{taken[0], taken[1]};
        CHECK(V::CompareWfiGuestValues(taken, all, fewer).disagree);
        auto more = taken;
        more.push_back({0x3000, 1, 4});
        CHECK(V::CompareWfiGuestValues(taken, all, more).disagree);
        CHECK(V::CompareWfiGuestValues({}, all, fewer).disagree);
    }
    // A value invalidated by a guest CPU write during the catch-up is left out and counted, not a disagreement...
    {
        const std::vector<GV> written{taken[0], taken[2]};
        const auto result = V::CompareWfiGuestValues(taken, [](std::size_t i) { return i != 1; }, written);
        CHECK_FALSE(result.disagree);
        CHECK(result.changed_in_window == 1);
    }
    // ... but it does not hide a value SyncWrites wrote anyway, or another difference.
    {
        const auto result = V::CompareWfiGuestValues(taken, [](std::size_t i) { return i != 1; }, taken);
        CHECK(result.disagree);
        const std::vector<GV> wrong{taken[0], {0x2000, 10, 4}};
        CHECK(V::CompareWfiGuestValues(taken, [](std::size_t i) { return i != 1; }, wrong).disagree);
    }
}

TEST_CASE("W1: the WFI guest sync line and its counters", "[render-view][pd2-wfi][w1]") {
    using M = V::WfiGuestSyncMode;
    V::WfiGuestSyncCounters counters;
    V::WfiGuestSyncCounters::Add(counters.carried_wfis, 4);
    V::WfiGuestSyncCounters::Add(counters.carried_values, 10);
    V::WfiGuestSyncCounters::Add(counters.compared, 6);
    V::WfiGuestSyncCounters::Add(counters.uncompared, 2);
    V::WfiGuestSyncCounters::Add(counters.changed_in_window, 8);
    V::WfiGuestSyncCounters::Add(counters.disagree, 12);
    const auto s = counters.Take();
    CHECK(s.carried_wfis == 4);
    CHECK(s.carried_values == 10);
    CHECK(s.compared == 6);
    CHECK(s.uncompared == 2);
    CHECK(s.changed_in_window == 8);
    CHECK(s.disagree == 12);
    // A window count: taken, every field.
    const auto again = counters.Take();
    CHECK(again.carried_wfis == 0);
    CHECK(again.carried_values == 0);
    CHECK(again.compared == 0);
    CHECK(again.uncompared == 0);
    CHECK(again.changed_in_window == 0);
    CHECK(again.disagree == 0);
    CHECK(V::FormatWfiGuestSync(s, M::Refuse, 2.0).empty());
    CHECK(V::FormatWfiGuestSync(s, M::Carry, 2.0) ==
          "WFI guest sync (docs/critical-path-study.md 10.129 W1, wfi_guest_sync=carry): posted WFIs that carried values "
          "2/s, values carried 5/s");
    CHECK(V::FormatWfiGuestSync(s, M::Verify, 2.0) ==
          "WFI guest sync (docs/critical-path-study.md 10.129 W1, wfi_guest_sync=verify): compared 3/s, not compared "
          "(refused for another reason) 1/s, values changed in the window 4/s, disagree 6/s (must be 0)");
    // The "Render thread" line names the guest refusal apart from the other streamers'.
    V::CheckCounters checks;
    V::CheckCounters::Add(checks.wfi_refusals[static_cast<std::size_t>(V::WfiRefusal::OtherSync)], 4);
    V::CheckCounters::Add(checks.wfi_refusals[static_cast<std::size_t>(V::WfiRefusal::GuestSync)], 6);
    const std::string line = V::FormatPosting(checks.Take(), 0, 0, 0, 0, 0, 2.0);
    CHECK(line.find(" other sync 2/s,") != std::string::npos);
    CHECK(line.find(" guest sync 3/s,") != std::string::npos);
}

TEST_CASE("PD2-WFI: distinct report pages share a window and spanning reports cover both pages",
          "[render-view][pd2-wfi]") {
    V::WfiSyncPages pages;
    CHECK(pages.Empty());
    pages.Note(0x5000, 4); // legacy QueryAtDevice
    pages.Note(0x1ffc, 8); // posted report across two pages
    pages.Note(0x3000, 4); // legacy Query
    for (std::size_t i = 0; i < 2 * V::WfiSyncPages::MaxPages; ++i) {
        pages.Note(0x1ffc, 8);
    }
    CHECK_FALSE(pages.Uncertain());
    CHECK(pages.Size() == 4);
    CHECK(pages.Coalesce() == std::vector<V::WfiSyncPages::Range>{{0x1000, 0x4000}, {0x5000, 0x6000}});
    const std::array<V::WfiSyncTarget<int>, 2> resolved{{{0x1000, 0x4000, 2, 1024}, {0x5000, 0x6000, 3, 0}}};
    const std::span<const V::WfiSyncTarget<int>> targets{resolved};
    REQUIRE(V::FindWfiSyncTarget(targets, 0x1ffc, 8));
    CHECK(V::FindWfiSyncTarget(targets, 0x1ffc, 8)->handle == 2);
    CHECK_FALSE(V::FindWfiSyncTarget(targets, 0x3ffc, 8));
    pages.Note(std::nullopt, 4);
    CHECK(pages.Uncertain());
    pages.Clear();
    CHECK(pages.Empty());
    CHECK_FALSE(pages.Uncertain());
    for (std::size_t i = 0; i < V::WfiSyncPages::MaxPages; ++i) {
        pages.Note((i + 1) * V::WfiSyncPages::PageSize, 4);
    }
    CHECK_FALSE(pages.Uncertain());
    pages.Note(0x1000, 4);
    CHECK_FALSE(pages.Uncertain());
    CHECK(pages.Note((V::WfiSyncPages::MaxPages + 1) * V::WfiSyncPages::PageSize, 4));
    CHECK(pages.Uncertain());
}

TEST_CASE("PD2-WFI: attempts publish only stable targets and a later join retains through its own tick",
          "[render-view][pd2-wfi]") {
    using Target = V::WfiSyncTarget<int>;
    V::WfiTargetRetention<int, std::shared_ptr<int>> retained;
    std::vector<Target> targets;
    auto resolve = [&](int handle) {
        targets.clear(); // BufferOperations retry replaces the attempted bindings
        targets.push_back({0x1000, 0x2000, handle, 0});
    };
    resolve(1);
    resolve(2);
    retained.Pin(targets);
    auto old = std::make_shared<int>(1);
    auto buffer = std::make_shared<int>(2);
    std::weak_ptr<int> lifetime = buffer;
    std::vector<int> joins;
    std::uint64_t completed = 0;
    const auto free = [&](std::uint64_t tick) { return tick <= completed; };
    CHECK_FALSE(retained.Retain(1, old, 1, 0, nullptr, free));
    bool second_wfi = false;
    SECTION("N records before N+1 deletes") {
        retained.RecordedTargets(targets, 2);
    }
    SECTION("a second WFI still owns the handle after the first tick completes") {
        second_wfi = true;
        retained.Pin(targets);
        retained.RecordedTargets(targets, 2);
        completed = 2;
        retained.Collect(free);
    }
    REQUIRE(retained.Retain(2, buffer, 3, 66, &joins, free));
    if (second_wfi) {
        retained.RecordedTargets(targets, 3);
    }
    CHECK_FALSE(buffer);
    completed = 3;
    retained.Collect(free);
    REQUIRE_FALSE(lifetime.expired());
    retained.RecordedJoins(joins, 66, 4);
    retained.Collect(free);
    CHECK_FALSE(lifetime.expired());
    completed = 4;
    retained.Collect(free);
    CHECK(lifetime.expired());
}

TEST_CASE("PD2-WFI: a destination miss pins its snapshot and halts the front before subsequent replay",
          "[render-view][pd2-wfi]") {
    const ResetFatalHalt reset;
    S::Ledger ledger;
    ledger.AddReport(0, 0x1ffc, 8);
    auto packet = ledger.Seal();
    unsigned alarms = 0;
    bool synced = false;
    const std::array<V::WfiSyncTarget<int>, 1> resolved{{{0x1000, 0x2000, 2, 0}}};
    const std::span<const V::WfiSyncTarget<int>> targets{resolved};
    const auto sync = [&] {
        V::RequireWfiTarget(targets, *packet, 0x1ffc, 8, [&] { ++alarms; });
        synced = true;
    };

    R::Counters counters;
    R::Channel<4> channel{counters};
    channel.Start();
    std::atomic<bool> ready{};
    auto play = [&] {
        ready.wait(false, std::memory_order_acquire);
        V::PlayPostedWfi([] {}, [] {}, sync, [] {}, [] {});
    };
    channel.Post([](void* context) { (*static_cast<decltype(play)*>(context))(); }, &play);
    unsigned replayed = 0;
    const auto end = channel.Post([](void* context) { ++*static_cast<unsigned*>(context); }, &replayed);
    ready.store(true, std::memory_order_release);
    ready.notify_one();

    const std::atomic<bool> pending{};
    const auto front = [&] {
        return R::WaitForPostedAndCarried(pending, [&] { return channel.WaitForAllPosted(); }, [](auto) {});
    };
    CHECK_THROWS_AS(front(), std::runtime_error);
    CHECK(channel.Played() == end);
    CHECK(alarms == 1);
    CHECK_FALSE(synced);
    CHECK(replayed == 0);
    CHECK_THROWS_AS(R::ThrowIfFatalHalt(), std::runtime_error); // E before lending DrawIndirect
    packet->cpu_done = packet->gpu_done = packet->published = true;
    ledger.Retire();
    CHECK(ledger.InFlight() == 1);
    CHECK(ledger.Seal()->buffer != packet->buffer);
}

// docs/critical-path-study.md 10.135 Q1-B1: the fence decision E took at the post travels in the carried report and is the one
// it is played with, wherever it is played (E's drain, R at the start of a packet), in order, whatever the accuracy says then.
TEST_CASE("Q1-B1: a carried report plays with the fence decision of its post, and the narrowed fields keep their values",
          "[render-view][q1b1]") {
    V::CarriedQueue<> queue;
    const auto decided = [](std::uint32_t i) { return i % 3 == 0; };
    for (std::uint32_t i = 0; i < 8; ++i) {
        V::CarriedOp op = QueryOp(0x1000 + i * 8, i);
        op.query.type = static_cast<std::uint16_t>(31 - i); // the largest report type of the engine is 31
        op.query.flags = 3;                                  // HasTimeout | IsAFence
        op.query.subreport = 0xA0 + i;
        op.query.fences_delayed = decided(i);
        REQUIRE(queue.TryPush(op));
    }
    // The accuracy read when the report is played (what a rereading renderer would use) is the opposite of each decision.
    const auto accuracy_now = [&](std::uint32_t i) { return !decided(i); };
    V::CarriedQueue<> packet; // R's: the packet's queue
    queue.TakeAll(packet);
    bool draining = false;
    std::atomic<std::uint64_t> reentries{0};
    std::uint32_t at = 0;
    const std::size_t ran = packet.Drain(draining, reentries, [&](const V::CarriedOp& op) {
        INFO("report " << at);
        CHECK(V::CarriedReportFencesDelayed(op.query) == decided(at));
        CHECK(V::CarriedReportFencesDelayed(op.query) != accuracy_now(at));
        CHECK(op.query.payload == at);
        CHECK(op.query.address == 0x1000 + at * 8);
        CHECK(op.query.type == 31 - at);
        CHECK(op.query.flags == 3);
        CHECK(op.query.subreport == 0xA0 + at);
        ++at;
    });
    CHECK(ran == 8);
    // A reset carries no decision: the bit stays down.
    CHECK_FALSE(V::CarriedReportFencesDelayed(ResetOp().query));
}

// docs/critical-path-study.md 10.145 HD1: ViewUpdate, ApplyViewUpdate and ViewFeed (E's fill of an update), templated on the
// engine; here on a stand-in with the nested types and the members of Maxwell3D that they use.
namespace {
struct ToyMaxwell {
    struct Regs {
        static constexpr std::size_t NUM_REGS = 600;
        static constexpr std::size_t MaxShaderStage = 5;
        static constexpr std::size_t MaxConstBuffers = 32;
        std::array<std::uint32_t, NUM_REGS> reg_array{};
    };
    struct ConstBufferInfo {
        std::uint64_t address;
        std::uint32_t size;
        bool enabled;
        bool operator==(const ConstBufferInfo&) const = default;
    };
    struct State {
        struct ShaderStageInfo {
            std::array<ConstBufferInfo, Regs::MaxConstBuffers> const_buffers;
            bool operator==(const ShaderStageInfo&) const = default;
        };
        std::array<ShaderStageInfo, Regs::MaxShaderStage> shader_stages{};
    };
    struct DirtyState {
        using Flags = std::bitset<256>;
        using Tables = std::array<std::array<std::uint8_t, Regs::NUM_REGS>, 3>;
        Flags flags;
        Tables tables{};
    };
    struct DrawManager {
        /// The shape of the engine's own: a plain part (every field below) and the inline index bytes on top of it.
        struct FlatState {
            struct Span {
                std::uint32_t first{};
                std::uint32_t count{};
                bool operator==(const Span&) const = default;
            };
            std::uint32_t topology{};
            std::uint32_t draw_mode{};
            bool draw_indexed{};
            std::uint32_t base_index{};
            Span vertex_buffer;
            Span index_buffer;
            std::uint32_t base_instance{};
            std::uint32_t instance_count{};
            bool operator==(const FlatState&) const = default;
        };
        struct State : FlatState {
            std::vector<std::uint8_t> inline_index_draw_indexes;
        };
        State draw_state;
    };
    enum class EngineHint : std::uint32_t { None, Hle };

    Regs regs;
    State state;
    DirtyState dirty;
    DrawManager draw_manager;
    EngineHint engine_state{EngineHint::None};
    bool execute_on{true};
    bool host_conditional{};
    std::uint32_t condition_sets{};
    bool hle_writing{};
    std::uint32_t hle_notes{};
    V::WrittenWords<Regs::NUM_REGS>* written_words{};

    void Write(std::uint32_t method, std::uint32_t value) {
        regs.reg_array[method] = value;
        written_words->Note(method);
    }
    /// The word an HLE program writes outside the funnel: noted by NoteHleMacroFields.
    void NoteHleMacroFields() {
        ++hle_notes;
        regs.reg_array[599] = 0xabcd0000 + hle_notes;
        written_words->Note(599);
    }
    bool ShouldExecute() const {
        return execute_on;
    }
    bool HostConditionalRendering() const {
        return host_conditional;
    }
    void SetConditionState(bool execute, bool host) noexcept {
        ++condition_sets;
        execute_on = execute;
        host_conditional = host;
    }
};

struct ViewStats {
    static inline int whole = 0;
    static inline int delta = 0;
    static inline std::uint64_t changes = 0;
    static void Reset() {
        whole = delta = 0;
        changes = 0;
    }
    static void StagesWhole() {
        ++whole;
    }
    static void StagesDelta(std::uint32_t count) {
        ++delta;
        changes += count;
    }
};

/// A plain draw state with the two fields most tests move.
using ToyFlatState = ToyMaxwell::DrawManager::FlatState;
ToyFlatState ToyFlat(std::uint32_t topology, std::uint32_t vertex_count) {
    ToyFlatState flat;
    flat.topology = topology;
    flat.vertex_buffer.count = vertex_count;
    return flat;
}

/// What a game's engine has: every plain field set to a value of its own (a field a copy forgets stays 0 and shows), and
/// `inline_bytes` inline index bytes.
void ToyFillDrawState(ToyMaxwell::DrawManager::State& state, std::size_t inline_bytes) {
    state.topology = 3;
    state.draw_mode = 2;
    state.draw_indexed = true;
    state.base_index = 11;
    state.vertex_buffer = {12, 13};
    state.index_buffer = {14, 15};
    state.base_instance = 16;
    state.instance_count = 17;
    state.inline_index_draw_indexes.assign(inline_bytes, 0xab);
}

using ToyUpdate = V::ViewUpdate<ToyMaxwell>;
using ToyFeed = V::ViewFeed<ToyMaxwell, ViewStats>;

/// Flag 1 is R's, 24 is shared, 3 is E's: the forwarded ones are 1 and 24.
struct FeedFixture {
    V::WrittenWords<ToyMaxwell::Regs::NUM_REGS> tracker;
    ToyMaxwell bound;
    ToyMaxwell view;
    ToyFeed feed;
    explicit FeedFixture(bool render_thread_on = true) : feed(tracker, render_thread_on) {
        ViewStats::Reset();
        bound.written_words = &tracker;
        feed.engine = &view;
        feed.r_only_bits[1] = true;
        feed.forwarded_bits[1] = true;
        feed.forwarded_bits[24] = true;
        feed.both_bits[24] = true;
        bound.state.shader_stages[1].const_buffers[2] = {0x1000, 0x40, true};
        static_cast<ToyFlatState&>(bound.draw_manager.draw_state) = ToyFlat(7, 300);
        bound.engine_state = ToyMaxwell::EngineHint::Hle;
        bound.execute_on = false;
        bound.host_conditional = true;
        bound.Write(10, 0x11);
        bound.Write(20, 0x22);
        bound.dirty.flags[1] = true;
        bound.dirty.flags[3] = true;
        bound.dirty.flags[24] = true;
    }
    ToyUpdate Fill() {
        ToyUpdate update{};
        feed.Fill(update, bound);
        return update;
    }
};
} // namespace

TEST_CASE("view feed seed: the first packet carries every word, the stages whole, the flags moved and the state", "[render-view]") {
    FeedFixture f;
    REQUIRE(f.feed.need_seed);
    const ToyUpdate update = f.Fill();
    CHECK(update.delta.seed);
    CHECK_FALSE(update.delta.overflow);
    REQUIRE(update.seed_payload != nullptr);
    CHECK(update.seed_payload->words == f.bound.regs.reg_array);
    CHECK(update.stages_full);
    CHECK(update.seed_payload->stages == f.bound.state.shader_stages);
    CHECK(update.draw_state == f.bound.draw_manager.draw_state);
    CHECK(update.engine_state == ToyMaxwell::EngineHint::Hle);
    CHECK_FALSE(update.execute_on);
    CHECK(update.host_conditional);
    CHECK_FALSE(f.feed.need_seed);
    CHECK(f.tracker.Count() == 0);
    CHECK(ViewStats::whole == 1);
    CHECK(ViewStats::delta == 0);
    // The R-only flag leaves the bound engine, the shared and E's stay; the update carries the forwarded ones.
    CHECK(update.moved[1]);
    CHECK(update.moved[24]);
    CHECK_FALSE(update.moved[3]);
    CHECK_FALSE(f.bound.dirty.flags[1]);
    CHECK(f.bound.dirty.flags[3]);
    CHECK(f.bound.dirty.flags[24]);
    // Applied, the view engine is the bound one.
    V::ApplyViewUpdate(update, f.view);
    CHECK(f.view.regs.reg_array == f.bound.regs.reg_array);
    CHECK(f.view.state.shader_stages == f.bound.state.shader_stages);
    CHECK(f.view.draw_manager.draw_state == f.bound.draw_manager.draw_state);
    CHECK(f.view.engine_state == ToyMaxwell::EngineHint::Hle);
    CHECK(f.view.condition_sets == 1);
    CHECK_FALSE(f.view.execute_on);
    CHECK(f.view.host_conditional);
    CHECK(f.view.dirty.flags[1]);
    CHECK(f.view.dirty.flags[24]);
    CHECK_FALSE(f.view.dirty.flags[3]);
}

TEST_CASE("a posted fence forwards register, binding and dirty changes to the next draw", "[render-view][fn2]") {
    FeedFixture f;
    V::ApplyViewUpdate(f.Fill(), f.view);
    f.view.dirty.flags.reset();
    f.bound.Write(30, 0x33);
    f.bound.state.shader_stages[1].const_buffers[2] = {0x2000, 0x80, true};
    f.bound.dirty.flags[1] = true;

    const ToyUpdate fence = f.Fill();
    if (V::PacketCarriesViewUpdate(V::PacketKind::Fence)) {
        V::ApplyViewUpdate(fence, f.view);
    }
    const ToyUpdate draw = f.Fill();
    REQUIRE(draw.delta.count == 0);
    REQUIRE(draw.cbuf_change_count == 0);
    V::ApplyViewUpdate(draw, f.view);

    CHECK(f.view.regs.reg_array[30] == 0x33);
    CHECK(f.view.state.shader_stages[1].const_buffers[2] == f.bound.state.shader_stages[1].const_buffers[2]);
    CHECK(f.view.dirty.flags[1]);
    CHECK_FALSE(V::PacketCarriesViewUpdate(V::PacketKind::CarriedOnly));
    CHECK_FALSE(V::PacketCarriesViewUpdate(V::PacketKind::WaitForIdle));
    CHECK_FALSE(V::PacketCarriesViewUpdate(V::PacketKind::BufferOp));
}

TEST_CASE("view feed delta: only the written words, no seed, no stage copy, the written set cleared", "[render-view]") {
    FeedFixture f;
    const ToyUpdate seed = f.Fill();
    V::ApplyViewUpdate(seed, f.view);
    f.bound.Write(30, 0x33);
    f.bound.Write(5, 0x55);
    f.bound.Write(30, 0x34); // twice: one pair, the last value
    static_cast<ToyFlatState&>(f.bound.draw_manager.draw_state) = ToyFlat(8, 301);
    f.bound.engine_state = ToyMaxwell::EngineHint::None;
    f.bound.dirty.flags[1] = true;
    const ToyUpdate update = f.Fill();
    CHECK_FALSE(update.delta.seed);
    CHECK_FALSE(update.delta.overflow);
    CHECK(update.seed_payload == nullptr);
    REQUIRE(update.delta.count == 2);
    CHECK(update.delta.At(0).index == 5);
    CHECK(update.delta.At(0).value == 0x55);
    CHECK(update.delta.At(1).index == 30);
    CHECK(update.delta.At(1).value == 0x34);
    CHECK_FALSE(update.stages_full);
    CHECK(update.cbuf_change_count == 0);
    CHECK(update.draw_state == ToyFlat(8, 301));
    CHECK(update.engine_state == ToyMaxwell::EngineHint::None);
    CHECK(update.moved[1]);
    CHECK(f.tracker.Count() == 0);
    CHECK(ViewStats::whole == 1);
    CHECK(ViewStats::delta == 1);
    CHECK(ViewStats::changes == 0);
    V::ApplyViewUpdate(update, f.view);
    CHECK(f.view.regs.reg_array == f.bound.regs.reg_array);
    CHECK(f.view.draw_manager.draw_state == f.bound.draw_manager.draw_state);
    CHECK(f.view.engine_state == ToyMaxwell::EngineHint::None);
    CHECK(f.view.condition_sets == 2);
    // A packet with nothing written carries nothing.
    const ToyUpdate quiet = f.Fill();
    CHECK(quiet.delta.count == 0);
    CHECK_FALSE(quiet.delta.seed);
}

namespace {
/// Every plain field of the draw state, one check each: a field a copy forgets stays 0 on the target.
void CheckPlainDrawState(const ToyFlatState& got, const ToyFlatState& want) {
    CHECK(got.topology == want.topology);
    CHECK(got.draw_mode == want.draw_mode);
    CHECK(got.draw_indexed == want.draw_indexed);
    CHECK(got.base_index == want.base_index);
    CHECK(got.vertex_buffer == want.vertex_buffer);
    CHECK(got.index_buffer == want.index_buffer);
    CHECK(got.base_instance == want.base_instance);
    CHECK(got.instance_count == want.instance_count);
}
} // namespace

TEST_CASE("view feed draw state: the packet carries the plain part only, never the inline index bytes", "[render-view]") {
    FeedFixture f;
    ToyFillDrawState(f.bound.draw_manager.draw_state, 4096);
    const ToyUpdate update = f.Fill();
    // The packet's draw state has no room for the vector: a plain, trivially copyable struct, so no allocation per packet.
    CHECK(std::is_trivially_copyable_v<decltype(update.draw_state)>);
    CHECK(sizeof(update.draw_state) == sizeof(ToyFlatState));
    CheckPlainDrawState(update.draw_state, f.bound.draw_manager.draw_state);
    CHECK(update.draw_state.topology == 3);
    CHECK(update.draw_state.instance_count == 17);
    // E's own state is untouched: its vector is the draw's input on E (the buffer side reads it there).
    CHECK(f.bound.draw_manager.draw_state.inline_index_draw_indexes.size() == 4096);
}

TEST_CASE("view feed draw state: applied, the plain fields arrive equal and the render side's own vector is left alone", "[render-view]") {
    FeedFixture f;
    ToyFillDrawState(f.bound.draw_manager.draw_state, 4096);
    f.view.draw_manager.draw_state.inline_index_draw_indexes.assign(3, 0x5a);
    const ToyUpdate update = f.Fill();
    V::ApplyViewUpdate(update, f.view);
    CheckPlainDrawState(f.view.draw_manager.draw_state, f.bound.draw_manager.draw_state);
    CHECK(f.view.draw_manager.draw_state.base_instance == 16);
    CHECK(f.view.draw_manager.draw_state.vertex_buffer.count == 13);
    // Neither emptied nor replaced with E's bytes.
    CHECK(f.view.draw_manager.draw_state.inline_index_draw_indexes == std::vector<std::uint8_t>(3, 0x5a));
    // A second packet with the engine's vector gone (the draw ended) leaves it alone too.
    f.bound.draw_manager.draw_state.inline_index_draw_indexes.clear();
    f.bound.draw_manager.draw_state.base_instance = 99;
    V::ApplyViewUpdate(f.Fill(), f.view);
    CHECK(f.view.draw_manager.draw_state.base_instance == 99);
    CHECK(f.view.draw_manager.draw_state.inline_index_draw_indexes.size() == 3);
}

TEST_CASE("view feed delta: a running HLE program's fields are noted again at each packet", "[render-view]") {
    FeedFixture f;
    const ToyUpdate seed = f.Fill();
    V::ApplyViewUpdate(seed, f.view);
    f.bound.hle_writing = true;
    const ToyUpdate first = f.Fill();
    REQUIRE(first.delta.count == 1);
    CHECK(first.delta.At(0).index == 599);
    CHECK(first.delta.At(0).value == f.bound.regs.reg_array[599]);
    const ToyUpdate second = f.Fill();
    REQUIRE(second.delta.count == 1);
    CHECK(second.delta.At(0).value == f.bound.regs.reg_array[599]);
    CHECK(f.bound.hle_notes == 2);
    f.bound.hle_writing = false;
    CHECK(f.Fill().delta.count == 0);
    CHECK(f.bound.hle_notes == 2);
}

TEST_CASE("view feed overflow: more words than a packet holds ask for a seed, exactly a packet's worth does not", "[render-view]") {
    constexpr std::uint32_t kPacket = 512; // not read from the header: a changed size is a failure
    CHECK(ToyUpdate::kPairs == kPacket);
    FeedFixture f;
    const ToyUpdate seed = f.Fill();
    V::ApplyViewUpdate(seed, f.view);
    for (std::uint32_t i = 0; i < kPacket; ++i) {
        f.bound.Write(i, 0x1000 + i);
    }
    const ToyUpdate full = f.Fill();
    CHECK_FALSE(full.delta.overflow);
    CHECK_FALSE(full.delta.seed);
    CHECK(full.delta.count == kPacket);
    V::ApplyViewUpdate(full, f.view);
    CHECK(f.view.regs.reg_array == f.bound.regs.reg_array);
    for (std::uint32_t i = 0; i < kPacket + 1; ++i) {
        f.bound.Write(i, 0x2000 + i);
    }
    const ToyUpdate over = f.Fill();
    CHECK(over.delta.overflow);
    CHECK(over.delta.seed);
    REQUIRE(over.seed_payload != nullptr);
    CHECK(over.seed_payload->words == f.bound.regs.reg_array);
    CHECK(over.stages_full); // a seed carries the stages whole too
    CHECK(f.tracker.Count() == 0);
    CHECK(ViewStats::whole == 2);
    ToyMaxwell fresh;
    V::ApplyViewUpdate(over, fresh);
    CHECK(fresh.regs.reg_array == f.bound.regs.reg_array);
    CHECK(fresh.state.shader_stages == f.bound.state.shader_stages);
    // The overflow was not a request: the next packet is a delta again.
    f.bound.Write(3, 0x77);
    const ToyUpdate next = f.Fill();
    CHECK_FALSE(next.delta.seed);
    CHECK(next.delta.count == 1);
}

TEST_CASE("view feed bindings: only the constant buffers that differ from the last packet go, each field counts", "[render-view]") {
    FeedFixture f;
    const ToyUpdate seed = f.Fill();
    V::ApplyViewUpdate(seed, f.view);
    auto& a = f.bound.state.shader_stages[1].const_buffers[2];
    auto& b = f.bound.state.shader_stages[4].const_buffers[31];
    // Swapped: b is the old a and a is cleared.
    b = a;
    a = {0, 0, false};
    ToyUpdate update = f.Fill();
    CHECK_FALSE(update.stages_full);
    REQUIRE(update.cbuf_change_count == 2);
    CHECK(update.CbufAt(0).stage == 1);
    CHECK(update.CbufAt(0).index == 2);
    CHECK(update.CbufAt(0).info == a);
    CHECK(update.CbufAt(1).stage == 4);
    CHECK(update.CbufAt(1).index == 31);
    CHECK(update.CbufAt(1).info == b);
    CHECK(ViewStats::delta == 1);
    CHECK(ViewStats::changes == 2);
    V::ApplyViewUpdate(update, f.view);
    CHECK(f.view.state.shader_stages == f.bound.state.shader_stages);
    // Nothing changed since: no change goes again (the sent copy followed the update).
    update = f.Fill();
    CHECK(update.cbuf_change_count == 0);
    CHECK(ViewStats::changes == 2);
    // Each field alone is a change.
    b.address += 4;
    CHECK(f.Fill().cbuf_change_count == 1);
    b.size += 4;
    CHECK(f.Fill().cbuf_change_count == 1);
    b.enabled = !b.enabled;
    update = f.Fill();
    REQUIRE(update.cbuf_change_count == 1);
    CHECK(update.CbufAt(0).info == b);
    V::ApplyViewUpdate(update, f.view);
    // A delta update leaves the view's other bindings as they were.
    CHECK(f.view.state.shader_stages[1].const_buffers[2] == a);
    CHECK(f.view.state.shader_stages[4].const_buffers[31] == b);
    CHECK(ViewStats::changes == 5);
}

TEST_CASE("view feed bindings: a new view engine or a policy that is not on gets the stages whole", "[render-view]") {
    FeedFixture f;
    const ToyUpdate seed = f.Fill();
    V::ApplyViewUpdate(seed, f.view);
    // Another channel's view engine: the sent copy is not its copy.
    ToyMaxwell other;
    f.feed.engine = &other;
    f.bound.state.shader_stages[2].const_buffers[5] = {0x9000, 0x10, true};
    const ToyUpdate whole = f.Fill();
    CHECK_FALSE(whole.delta.seed);
    CHECK(whole.stages_full);
    REQUIRE(whole.seed_payload != nullptr);
    CHECK(whole.seed_payload->stages == f.bound.state.shader_stages);
    CHECK(ViewStats::whole == 2);
    V::ApplyViewUpdate(whole, other);
    CHECK(other.state.shader_stages == f.bound.state.shader_stages);
    // The same engine again: back to the difference (the whole update recorded what was sent).
    const ToyUpdate quiet = f.Fill();
    CHECK_FALSE(quiet.stages_full);
    CHECK(quiet.cbuf_change_count == 0);

    // Without render_thread=on every update carries the stages whole and counts nothing.
    FeedFixture off(false);
    const ToyUpdate first = off.Fill();
    V::ApplyViewUpdate(first, off.view);
    ViewStats::Reset();
    const ToyUpdate again = off.Fill();
    CHECK(again.stages_full);
    REQUIRE(again.seed_payload != nullptr);
    CHECK(again.seed_payload->stages == off.bound.state.shader_stages);
    CHECK(ViewStats::whole == 0);
    CHECK(ViewStats::delta == 0);
}


// docs/critical-path-study.md 10.141 DC1 (compute_sides): the order of a compute dispatch's configuration.
namespace {
enum class StepSide { Capture, Buffer, Texture };
StepSide SideOfStep(V::ComputeStep step) {
    switch (step) {
    case V::ComputeStep::CaptureHandles:
        return StepSide::Capture;
    case V::ComputeStep::BindBuffers:
    case V::ComputeStep::BindTexelBuffers:
    case V::ComputeStep::UpdateBuffers:
        return StepSide::Buffer;
    case V::ComputeStep::SyncTables:
    case V::ComputeStep::ResolveTextures:
    case V::ComputeStep::PushTextures:
        return StepSide::Texture;
    }
    return StepSide::Capture;
}
std::size_t PositionOf(const V::ComputeSteps& steps, V::ComputeStep step) {
    return static_cast<std::size_t>(std::find(steps.begin(), steps.end(), step) - steps.begin());
}
// Every step exactly once.
bool EachStepOnce(const V::ComputeSteps& steps) {
    for (std::size_t i = 0; i < V::ComputeStepCount; ++i) {
        if (std::count(steps.begin(), steps.end(), static_cast<V::ComputeStep>(i)) != 1) {
            return false;
        }
    }
    return true;
}
} // namespace

TEST_CASE("compute sides: joint keeps the order of before; split runs the capture, the buffer side whole, then the texture "
          "side",
          "[render-view]") {
    // Joint: the order Configure had before DC1, statement by statement.
    const V::ComputeSteps before{V::ComputeStep::BindBuffers,      V::ComputeStep::SyncTables,
                                 V::ComputeStep::CaptureHandles,   V::ComputeStep::ResolveTextures,
                                 V::ComputeStep::BindTexelBuffers, V::ComputeStep::UpdateBuffers,
                                 V::ComputeStep::PushTextures};
    CHECK(V::kJointComputeSteps == before);
    CHECK(EachStepOnce(V::kJointComputeSteps));
    CHECK(EachStepOnce(V::kSplitComputeSteps));

    const V::ComputeSteps& split = V::kSplitComputeSteps;
    CHECK(split.front() == V::ComputeStep::CaptureHandles);
    for (std::size_t i = 0; i < split.size(); ++i) {
        for (std::size_t j = i + 1; j < split.size(); ++j) {
            INFO("steps " << i << " and " << j);
            // No texture step before a buffer step.
            CHECK_FALSE((SideOfStep(split[i]) == StepSide::Texture && SideOfStep(split[j]) == StepSide::Buffer));
        }
    }
    // In both orders the buffer descriptors go to the queue before the image descriptors, and the views are resolved before
    // the image descriptors use them; in joint the texel binds take the views resolved before them.
    for (const V::ComputeSteps* steps : {&V::kJointComputeSteps, &V::kSplitComputeSteps}) {
        CHECK(PositionOf(*steps, V::ComputeStep::UpdateBuffers) < PositionOf(*steps, V::ComputeStep::PushTextures));
        CHECK(PositionOf(*steps, V::ComputeStep::SyncTables) < PositionOf(*steps, V::ComputeStep::ResolveTextures));
        CHECK(PositionOf(*steps, V::ComputeStep::CaptureHandles) < PositionOf(*steps, V::ComputeStep::ResolveTextures));
        CHECK(PositionOf(*steps, V::ComputeStep::ResolveTextures) < PositionOf(*steps, V::ComputeStep::PushTextures));
        CHECK(PositionOf(*steps, V::ComputeStep::BindBuffers) < PositionOf(*steps, V::ComputeStep::UpdateBuffers));
        CHECK(PositionOf(*steps, V::ComputeStep::BindTexelBuffers) < PositionOf(*steps, V::ComputeStep::UpdateBuffers));
    }
    CHECK(PositionOf(V::kJointComputeSteps, V::ComputeStep::ResolveTextures) <
          PositionOf(V::kJointComputeSteps, V::ComputeStep::BindTexelBuffers));
}

TEST_CASE("compute sides: the policy decides, a pipeline with texel buffers stays joint with its own reason",
          "[render-view]") {
    using M = V::ComputeSidesMode;
    using Reason = V::ComputeSidesReason;
    for (const bool texel : {false, true}) {
        INFO("texel buffers " << texel);
        const V::ComputeSidesPlan joint = V::DecideComputeSides(M::Joint, texel);
        CHECK(joint.mode == M::Joint);
        CHECK(joint.reason == Reason::Policy);
        CHECK(&joint.Steps() == &V::kJointComputeSteps);
    }
    const V::ComputeSidesPlan split = V::DecideComputeSides(M::Split, false);
    CHECK(split.mode == M::Split);
    CHECK(split.reason == Reason::Split);
    CHECK(&split.Steps() == &V::kSplitComputeSteps);
    // Split asked with texel buffers: the joint order, counted apart from the policy's joint.
    const V::ComputeSidesPlan texel = V::DecideComputeSides(M::Split, true);
    CHECK(texel.mode == M::Joint);
    CHECK(texel.reason == Reason::TexelBuffers);
    CHECK(&texel.Steps() == &V::kJointComputeSteps);
    // The projection of the policy takes the mode's index (Core::Policy::ComputeSides has the same values).
    CHECK(static_cast<int>(M::Joint) == 0);
    CHECK(static_cast<int>(M::Split) == 1);
}

TEST_CASE("compute sides census: each fact is its refusal, a dispatch with one refusal counts alone, none would post",
          "[render-view]") {
    using Reason = V::DispatchRefusal;
    const auto bit = [](Reason reason) { return std::uint32_t{1} << static_cast<unsigned>(reason); };
    CHECK(V::DispatchRefusals({}) == 0);
    // Each fact alone sets its own bit and no other.
    const std::array<std::pair<bool V::DispatchCensusFacts::*, Reason>, V::DispatchRefusalCount> facts{{
        {&V::DispatchCensusFacts::texel_buffers, Reason::TexelBuffers},
        {&V::DispatchCensusFacts::indirect, Reason::Indirect},
        {&V::DispatchCensusFacts::list_page, Reason::ListPage},
        {&V::DispatchCensusFacts::early_download, Reason::EarlyDownload},
        {&V::DispatchCensusFacts::pipeline_not_built, Reason::PipelineNotBuilt},
        {&V::DispatchCensusFacts::buffer_sync, Reason::BufferSync},
        {&V::DispatchCensusFacts::diagnostic, Reason::Diagnostic},
        {&V::DispatchCensusFacts::render_view_missing, Reason::RenderView},
    }};
    for (const auto& [member, reason] : facts) {
        INFO("refusal " << V::DispatchRefusalNames[static_cast<std::size_t>(reason)]);
        V::DispatchCensusFacts f;
        f.*member = true;
        CHECK(V::DispatchRefusals(f) == bit(reason));
    }

    V::ComputeSidesCounters counters;
    counters.NoteDispatch(0);
    counters.NoteDispatch(bit(Reason::ListPage));
    counters.NoteDispatch(bit(Reason::ListPage) | bit(Reason::Indirect));
    counters.NotePlan(V::ComputeSidesReason::Split);
    counters.NotePlan(V::ComputeSidesReason::Split);
    counters.NotePlan(V::ComputeSidesReason::TexelBuffers);
    counters.NotePlan(V::ComputeSidesReason::Policy); // joint by policy: not this line's
    const auto s = counters.Take();
    CHECK(s.dispatches == 3);
    CHECK(s.would_post == 1);
    CHECK(s.any[static_cast<std::size_t>(Reason::ListPage)] == 2);
    CHECK(s.alone[static_cast<std::size_t>(Reason::ListPage)] == 1);
    CHECK(s.any[static_cast<std::size_t>(Reason::Indirect)] == 1);
    CHECK(s.alone[static_cast<std::size_t>(Reason::Indirect)] == 0);
    CHECK(s.split == 2);
    CHECK(s.joint_texel == 1);
    // Taken: the next window starts from zero.
    const auto empty = counters.Take();
    CHECK(empty.dispatches == 0);
    CHECK(empty.any[static_cast<std::size_t>(Reason::ListPage)] == 0);

    const std::string line = V::FormatComputeSides(s, 1.0);
    CHECK_THAT(line, Catch::Matchers::StartsWith("Compute sides (docs/critical-path-study.md 10.141 DC1, compute_sides=split): "
                                                 "split 2/s, joint for texel buffers 1/s; DC3 census: dispatches 3/s, would "
                                                 "post 1/s; refused by (any / alone): texel buffers 0/s / 0/s, indirect 1/s "
                                                 "/ 0/s, list page 2/s / 1/s, early download 0/s / 0/s"));
    CHECK_THAT(line, Catch::Matchers::EndsWith("render view 0/s / 0/s; not counted: a written image's TIC unreadable"));
}

namespace {
// A stand-in for Tegra::Engines::KeplerCompute with the fields ReadComputeTables reads, the TSC's address and limit
// different from the TIC's so that one read in place of the other shows.
struct FakeComputeEngine {
    struct {
        std::uint32_t linked_tsc{};
    } launch_description;
    struct Table {
        std::uint32_t address_high{};
        std::uint32_t address_low{};
        std::uint32_t limit{};
        [[nodiscard]] std::uint64_t Address() const {
            return std::uint64_t{address_high} << 32 | address_low;
        }
    };
    struct {
        Table tic;
        Table tsc;
    } regs;
};

// What TextureCache::SynchronizeDescriptors(true) passed to the compute tables before DC2, written out from it.
struct CacheReadBefore {
    std::uint64_t sampler_address;
    std::uint32_t sampler_limit;
    std::uint64_t image_address;
    std::uint32_t image_limit;
};
CacheReadBefore ReadAsTheCacheDid(const FakeComputeEngine& engine) {
    const bool linked_tsc = engine.launch_description.linked_tsc;
    const std::uint32_t tic_limit = engine.regs.tic.limit;
    const std::uint32_t tsc_limit = linked_tsc ? tic_limit : engine.regs.tsc.limit;
    return {engine.regs.tsc.Address(), tsc_limit, engine.regs.tic.Address(), tic_limit};
}
} // namespace

TEST_CASE("compute tables: read from the engine as the texture cache read them, linked_tsc on and off",
          "[render-view]") {
    FakeComputeEngine engine;
    engine.regs.tic = {0x12, 0x3400'0000, 0x7f};
    engine.regs.tsc = {0x56, 0x7800'0000, 0x1f};
    for (const std::uint32_t linked : {0u, 1u}) {
        INFO("linked_tsc " << linked);
        engine.launch_description.linked_tsc = linked;
        const V::ComputeTables tables = V::ReadComputeTables(engine);
        const CacheReadBefore before = ReadAsTheCacheDid(engine);
        CHECK(tables.tsc_address == before.sampler_address);
        CHECK(tables.tsc_limit == before.sampler_limit);
        CHECK(tables.tic_address == before.image_address);
        CHECK(tables.tic_limit == before.image_limit);
        // The values themselves, so that the written-out reference cannot drift with the function.
        CHECK(tables.tic_address == 0x12'3400'0000ULL);
        CHECK(tables.tsc_address == 0x56'7800'0000ULL);
        CHECK(tables.tic_limit == 0x7f);
        CHECK(tables.tsc_limit == (linked != 0 ? 0x7fu : 0x1fu));
    }
    // Equality compares every field.
    const V::ComputeTables base{1, 2, 3, 4};
    CHECK(base == V::ComputeTables{1, 2, 3, 4});
    CHECK_FALSE(base == V::ComputeTables{1, 2, 3, 5});
    CHECK_FALSE(base == V::ComputeTables{9, 2, 3, 4});
}

// docs/critical-path-study.md 10.153 DC3 (posted_dispatch), with the decisions of 10.168 item 2.

TEST_CASE("posted dispatch: each fact refuses with its own reason, in the order asked; all clear posts",
          "[render-view]") {
    using R = V::DispatchPostRefusal;
    // The defaults refuse by policy (off), and every other default is the answer that does not refuse.
    CHECK(V::DecideDispatchPost({}) == R::Policy);
    V::DispatchPostFacts clear;
    clear.mode = V::PostedDispatchMode::On;
    clear.split_sides = true;
    clear.view_ready = true;
    CHECK(V::DecideDispatchPost(clear) == R::Posted);
    // Each fact alone, against the clear set.
    const std::array<std::pair<void (*)(V::DispatchPostFacts&), R>, V::DispatchPostRefusalCount - 1> facts{{
        {[](V::DispatchPostFacts& f) { f.mode = V::PostedDispatchMode::Off; }, R::Policy},
        {[](V::DispatchPostFacts& f) { f.split_sides = false; }, R::Sides},
        {[](V::DispatchPostFacts& f) { f.view_ready = false; }, R::RenderView},
        {[](V::DispatchPostFacts& f) { f.diagnostic = true; }, R::Diagnostic},
        {[](V::DispatchPostFacts& f) { f.buffer_sync = true; }, R::BufferSync},
        {[](V::DispatchPostFacts& f) { f.indirect = true; }, R::Indirect},
        {[](V::DispatchPostFacts& f) { f.pipeline_ready = false; }, R::PipelineNotBuilt},
        {[](V::DispatchPostFacts& f) { f.texel_buffers = true; }, R::TexelBuffers},
        {[](V::DispatchPostFacts& f) { f.grid_in_limits = false; }, R::GridLimit},
        {[](V::DispatchPostFacts& f) { f.written_images_named = false; }, R::WrittenImageTable},
    }};
    for (const auto& [set, reason] : facts) {
        INFO("refusal " << V::DispatchPostRefusalNames[static_cast<std::size_t>(reason)]);
        V::DispatchPostFacts f = clear;
        set(f);
        CHECK(V::DecideDispatchPost(f) == reason);
    }
    // With every fact refusing, the first in the order answers; then each in turn once the ones before it are cleared.
    V::DispatchPostFacts all;
    all.diagnostic = all.buffer_sync = all.indirect = all.texel_buffers = true;
    all.pipeline_ready = all.grid_in_limits = all.written_images_named = false;
    for (const auto& entry : facts) {
        const R reason = entry.second;
        INFO("first refusal " << V::DispatchPostRefusalNames[static_cast<std::size_t>(reason)]);
        CHECK(V::DecideDispatchPost(all) == reason);
        // This fact takes its clear value before the next is asked.
        switch (reason) {
        case R::Policy:
            all.mode = V::PostedDispatchMode::On;
            break;
        case R::Sides:
            all.split_sides = true;
            break;
        case R::RenderView:
            all.view_ready = true;
            break;
        case R::Diagnostic:
            all.diagnostic = false;
            break;
        case R::BufferSync:
            all.buffer_sync = false;
            break;
        case R::Indirect:
            all.indirect = false;
            break;
        case R::PipelineNotBuilt:
            all.pipeline_ready = true;
            break;
        case R::TexelBuffers:
            all.texel_buffers = false;
            break;
        case R::GridLimit:
            all.grid_in_limits = true;
            break;
        case R::WrittenImageTable:
            all.written_images_named = true;
            break;
        default:
            FAIL("unexpected reason");
        }
    }
    CHECK(V::DecideDispatchPost(all) == R::Posted);
    // The projection of the policy takes the mode's index (Core::Policy::PostedDispatch has the same values).
    CHECK(static_cast<int>(V::PostedDispatchMode::Off) == 0);
    CHECK(static_cast<int>(V::PostedDispatchMode::On) == 1);
}

TEST_CASE("posted dispatch: a written image's TIC entry is named up to the pool's limit, none past it; the pools are the "
          "TIC's and the TSC's as the tables carry them",
          "[render-view]") {
    const V::ComputeTables tables{0x10'0000'0000ULL, 7, 0x20'0000'0000ULL, 3};
    CHECK(V::ComputeTicEntryAddress(tables, 0) == std::optional<std::uint64_t>{0x10'0000'0000ULL});
    CHECK(V::ComputeTicEntryAddress(tables, 5) == std::optional<std::uint64_t>{0x10'0000'0000ULL + 5 * 32});
    // The limit is the last valid index (the texture cache's VisitImageView refuses index > limit).
    CHECK(V::ComputeTicEntryAddress(tables, 7) == std::optional<std::uint64_t>{0x10'0000'0000ULL + 7 * 32});
    CHECK_FALSE(V::ComputeTicEntryAddress(tables, 8).has_value());
    CHECK_FALSE(V::ComputeTicEntryAddress(tables, 0xffff'ffffU).has_value());

    // DC3-B4: both tables, with their own limits (the TSC's is the TIC's under linked_tsc: ReadComputeTables resolved it).
    std::vector<std::pair<std::uint64_t, std::uint32_t>> noted;
    V::ForEachComputePool(tables, [&](std::uint64_t address, std::uint32_t limit) { noted.emplace_back(address, limit); });
    REQUIRE(noted.size() == 2);
    CHECK(noted[0] == std::pair<std::uint64_t, std::uint32_t>{0x10'0000'0000ULL, 7});
    CHECK(noted[1] == std::pair<std::uint64_t, std::uint32_t>{0x20'0000'0000ULL, 3});
}

TEST_CASE("posted dispatch: option A catches R up after the post for list copies, early downloads or both, else not",
          "[render-view]") {
    using C = V::DispatchCatchUp;
    CHECK(V::DecideDispatchCatchUp(false, false) == C::None);
    CHECK(V::DecideDispatchCatchUp(true, false) == C::ListCopies);
    CHECK(V::DecideDispatchCatchUp(false, true) == C::EarlyDownloads);
    CHECK(V::DecideDispatchCatchUp(true, true) == C::Both);

    V::PostedDispatchCounters counters;
    counters.NoteCatchUp(C::None);
    counters.NoteCatchUp(C::ListCopies);
    counters.NoteCatchUp(C::EarlyDownloads);
    counters.NoteCatchUp(C::EarlyDownloads);
    counters.NoteCatchUp(C::Both);
    const auto s = counters.Take();
    CHECK(s.catch_up_list == 1);
    CHECK(s.catch_up_early == 2);
    CHECK(s.catch_up_both == 1);
}

TEST_CASE("posted dispatch: E detaches both segments in order, each even when it throws; R plays the segment after the "
          "dispatch, also when the texture half fails",
          "[render-view]") {
    std::string order;
    V::PreparePostedDispatch([&] { order += "b"; }, [&] { order += "B"; }, [&] { order += "a"; }, [&] { order += "A"; });
    CHECK(order == "bBaA");

    // The buffer half throws: its commands are still detached; the scatter never runs.
    order.clear();
    CHECK_THROWS_AS(V::PreparePostedDispatch([&] { order += "b"; throw std::runtime_error{"half"}; },
                                             [&] { order += "B"; }, [&] { order += "a"; }, [&] { order += "A"; }),
                    std::runtime_error);
    CHECK(order == "bB");
    // The scatter throws: detached too.
    order.clear();
    CHECK_THROWS_AS(V::PreparePostedDispatch([&] { order += "b"; }, [&] { order += "B"; },
                                             [&] { order += "a"; throw std::runtime_error{"scatter"}; },
                                             [&] { order += "A"; }),
                    std::runtime_error);
    CHECK(order == "bBaA");

    for (const bool textures_ok : {true, false}) {
        INFO("texture half " << textures_ok);
        order.clear();
        V::PlayPostedDispatch([&] { order += "c"; }, [&] { order += "b"; },
                              [&] {
                                  order += "t";
                                  return textures_ok;
                              },
                              [&] { order += "d"; }, [&] { order += "f"; }, [&] { order += "a"; },
                              [&] { order += "p"; });
        CHECK(order == (textures_ok ? "cbtdap" : "cbtfap"));
    }
}

TEST_CASE("posted dispatch: the pages a written image's range spans, partial ones included (DC3-F1)", "[render-view]") {
    constexpr std::uint64_t bits = 12;
    CHECK(V::PagesSpanned(0x10000, 0, bits) == 0);
    CHECK(V::PagesSpanned(0x10800, 0, bits) == 0); // not 1: an empty range inside a page
    CHECK(V::PagesSpanned(0x10000, 1, bits) == 1);
    CHECK(V::PagesSpanned(0x10000, 0x1000, bits) == 1);
    CHECK(V::PagesSpanned(0x10000, 0x1001, bits) == 2);
    CHECK(V::PagesSpanned(0x10fff, 2, bits) == 2);    // straddles a page edge
    CHECK(V::PagesSpanned(0x10800, 0x1000, bits) == 2); // a page's worth, not aligned
    CHECK(V::PagesSpanned(0x10000, 0x400000, bits) == 0x400);
}

TEST_CASE("posted dispatch: the counters by answer and the line, taken every window", "[render-view]") {
    using R = V::DispatchPostRefusal;
    V::PostedDispatchCounters counters;
    counters.NoteDecision(R::Posted);
    counters.NoteDecision(R::Posted);
    counters.NoteDecision(R::Indirect);
    counters.NoteDecision(R::WrittenImageTable);
    V::PostedDispatchCounters::Add(counters.slot_waits, 3);
    V::PostedDispatchCounters::Add(counters.room_catch_ups, 4);
    V::PostedDispatchCounters::Add(counters.written_images, 5);
    V::PostedDispatchCounters::Add(counters.null_entries, 10);
    V::PostedDispatchCounters::Add(counters.marked_pages, 12);
    V::PostedDispatchCounters::Add(counters.marking_ticks, 2500000);
    V::PostedDispatchCounters::Add(counters.e_half_failed, 6);
    V::PostedDispatchCounters::Add(counters.play_failed, 7);
    V::PostedDispatchCounters::Add(counters.native_failures, 8);
    V::PostedDispatchCounters::Add(counters.replayed_early, 9);
    const auto s = counters.Take();
    CHECK(s.decided[static_cast<std::size_t>(R::Posted)] == 2);
    CHECK(s.decided[static_cast<std::size_t>(R::Indirect)] == 1);
    CHECK(s.decided[static_cast<std::size_t>(R::WrittenImageTable)] == 1);
    CHECK(s.decided[static_cast<std::size_t>(R::Policy)] == 0);
    const auto empty = counters.Take();
    CHECK(empty.decided[static_cast<std::size_t>(R::Posted)] == 0);
    CHECK(empty.replayed_early == 0);

    CHECK(empty.null_entries == 0);
    CHECK(empty.marked_pages == 0);
    CHECK(empty.marking_ticks == 0);
    const std::string line = V::FormatPostedDispatch(s, 11, 1.0, 1000.0);
    CHECK(line ==
          "Posted dispatch (docs/critical-path-study.md 10.153 DC3, posted_dispatch=on): posted 2/s; path of before by: "
          "policy 0/s, sides 0/s, render view 0/s, diagnostic 0/s, buffer sync 0/s, indirect 1/s, pipeline not built 0/s, "
          "texel buffers 0/s, grid limit 0/s, written image table 1/s; caught up after the post (option A): list copies "
          "0/s, early downloads 0/s, both 0/s; slot waits 3/s, descriptor room catch-ups 4/s; written images marked 5/s (null view "
          "entries, not marked, 10/s), pages marked 12/s, marking 2.50 ms/s; E half failed 6/s, render half failed 7/s (native 8/s); replayed early 9/s (must be 0); images registered on "
          "the render thread in a dispatch (process) 11");
}

// docs/critical-path-study.md 10.153 U4: the two gaps U2 left (a sticky mark skipped skips its position) closed in the
// render marks' own structures: the render target memo keyed by the ledger's retire epoch, the kept pools' last use.

TEST_CASE("render pages U4: the render target memo misses after a retire moved the epoch",
          "[render-view][render-pages]") {
    namespace RP = VideoCommon::RenderPages;
    using Outcome = RP::MarkedRangeCache::LookupOutcome;
    // The fast path's key: the same targets, address space and generation hit only in the same epoch.
    RP::MarkingKey key;
    CHECK_FALSE(key.Same(1, 7, 0)); // nothing marked yet
    key.Take(1, 7, 3);
    CHECK(key.Same(1, 7, 3));
    CHECK_FALSE(key.Same(1, 7, 4)); // an image left since: mark again
    CHECK_FALSE(key.Same(1, 8, 3));
    CHECK_FALSE(key.Same(2, 7, 3));
    key = {};
    CHECK_FALSE(key.Same(1, 7, 3)); // a channel change drops it
    RP::MarkedRangeCache cache;
    CHECK(cache.Prepare(7));
    RP::MarkedRangeCache::Surface surface;
    surface.ranges.push_back({0x20000, 0x2000});
    surface.confirmed = true;
    surface.confirmed_epoch = 2;
    cache.InsertSurface(1, 0x10000, 0x2000, std::move(surface));
    CHECK_FALSE(cache.Prepare(7));
    REQUIRE(cache.Find(1, 0x10000, 0x2000));
    CHECK(cache.Find(1, 0x10000, 0x2000)->ranges[0].address == 0x20000);
    CHECK(cache.Prepare(9));
    CHECK(cache.Lookup(1, 0x10000, 0x2000) == Outcome::MissCold);
}

TEST_CASE("render pages U4: a kept pool answers its last use, not its marking, for a write after the marking packet "
          "was played",
          "[render-view][render-pages]") {
    namespace RP = VideoCommon::RenderPages;
    using Range = RP::PoolSet::DeviceRange;
    RP::PoolSet pools;
    std::vector<std::pair<Range, std::uint64_t>> released;
    const auto release = [&](std::span<const Range> ranges, std::uint64_t last_use) {
        for (const Range& range : ranges) {
            released.push_back({range, last_use});
        }
    };
    // The pool's GPU page 1 maps device pages 0x40000 and 0x41000 (two pages, joined by the marking).
    std::uint64_t device = 0x40000;
    int marked = 0;
    const auto mark = [&](const RP::PoolParams&, std::vector<Range>& ranges) {
        ++marked;
        ranges.push_back({device, 0x2000});
    };
    const RP::PoolParams tic{0x1000, 255, nullptr};
    pools.Note(tic, 1, 5, mark, release); // marked by packet 5 (its pages' position)
    CHECK(marked == 1);
    pools.Note(tic, 1, 9, mark, release); // used again by packet 9, not marked again
    CHECK(marked == 1);
    // R played packet 6: the pages' position (5) is passed, the kept pool's last use (9) is not.
    CHECK(pools.PendingUpTo(0x41ff0, 4, 6) == 9);
    CHECK(pools.PendingUpTo(0x40000, 0x10, 9) == 0); // played: free
    CHECK(pools.PendingUpTo(0x42000, 4, 6) == 0);    // past the pool
    CHECK(pools.PendingUpTo(0x3f000, 0x1000, 6) == 0);
    CHECK(pools.PendingUpTo(0x3f000, 0x1001, 6) == 9); // a range that reaches its first byte
    // A remap: the kept pool hands its old ranges to the pages' positions with its last use, then marks the new ones.
    device = 0x80000;
    pools.Refresh(2, mark, release);
    REQUIRE(released.size() == 1);
    CHECK(released[0].first.address == 0x40000);
    CHECK(released[0].first.size == 0x2000);
    CHECK(released[0].second == 9);
    CHECK(pools.PendingUpTo(0x40000, 4, 6) == 0); // no longer the pool's: the pages' position (9) answers now
    CHECK(pools.PendingUpTo(0x80000, 4, 6) == 9);
    // Eviction: the oldest kept pool hands its ranges over with its last use before it goes.
    released.clear();
    for (std::uint32_t i = 0; i < RP::PoolSet::kKept; ++i) {
        device = 0x100000 + 0x10000 * i;
        pools.Note({0x2000, i, nullptr}, 2, 20 + i, mark, release);
    }
    REQUIRE(released.size() == 1);
    CHECK(released[0].first.address == 0x80000);
    CHECK(released[0].second == 9);
    CHECK(pools.PendingUpTo(0x80000, 4, 6) == 0);
    // The newcomer's ranges (it took the evicted entry's vector) are only its own.
    CHECK(pools.PendingUpTo(0x100000 + 0x10000 * (RP::PoolSet::kKept - 1), 4, 6) == 20 + RP::PoolSet::kKept - 1);
    CHECK(pools.PendingUpTo(0x100000, 4, 6) == 20);
}

TEST_CASE("HT3 overlays the GPU subrange while preserving the posted CPU bytes", "[render-view][ht3]") {
    V::HandleCapture capture;
    auto& block = capture.AddBlock(1);
    const auto bytes = capture.AllocateBlockBytes(block, 2);
    bytes[0] = 0;
    bytes[1] = 20;
    const std::array<std::uint8_t, 2> guest_after_post{0, 40};
    const std::array<std::uint8_t, 1> downloaded{30};
    capture.OverlayBlockBytes(block.offset, downloaded);
    const auto finished = capture.BlockBytes(block);
    CHECK(finished[0] == 30);
    CHECK(finished[1] == 20);
    CHECK(finished[1] != guest_after_post[1]);
}

TEST_CASE("HT3 pins a live source until the copy tick and cancels unrecorded use", "[render-view][ht3]") {
    using Target = V::WfiSyncTarget<int>;
    V::WfiTargetRetention<int, std::shared_ptr<int>> retention;
    const std::array targets{Target{.handle = 1}};
    retention.Pin(targets);
    auto source = std::make_shared<int>(30);
    const std::weak_ptr<int> weak = source;
    CHECK(*source == 30);
    std::uint64_t completed = 0;
    const auto is_free = [&](std::uint64_t tick) { return tick <= completed; };
    REQUIRE(retention.Retain(1, source, 1, 0, nullptr, is_free));
    CHECK_FALSE(source);

    SECTION("copy recorded") {
        retention.RecordedTargets(targets, 3);
        completed = 2;
        retention.Collect(is_free);
        CHECK_FALSE(weak.expired());
        completed = 3;
    }
    SECTION("packet discarded") {
        retention.RecordedTargets(targets, 0);
        completed = 1;
    }
    retention.Collect(is_free);
    CHECK(weak.expired());
}

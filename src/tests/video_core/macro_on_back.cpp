// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// video_core/macro_on_back.h (policy macro_on_back): the ownership of the front's register copies by ring position, the
// front's read and write rules, the routing, the code copy and the escape state machine. The model test runs a
// single-thread executor against a front and a back fed through a ring, with random interleavings of macro calls run on
// the back, front register reads and writes, shadow RAM modes, memory writers and code changes, and asserts that the
// front never sees a register value other than the single-thread one and that the back applies the same stream of
// effects. Run by tools/frame-stats-harness and by tests.exe.

#include <algorithm>
#include <cstdint>
#include <random>
#include <span>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/macro_on_back.h"

namespace {

namespace MOB = VideoCommon::MacroOnBack;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

constexpr u32 Track = 0, Passthrough = 2, Replay = 3;

// ---------------------------------------------------------------------------------------------------------------------
// The model. Registers 0..7; memory words 0..7; three macro starts.
constexpr u32 N = 8;
constexpr u32 M = 8;

/// One effect, as the single-thread executor and the back apply it.
struct Effect {
    enum Kind : std::uint8_t { Write, Control, Memory } kind;
    u32 a, b;
    bool operator==(const Effect&) const = default;
};

/// An engine: registers, shadow RAM, shadow control, memory, and the stream of effects it applied.
struct Engine {
    std::vector<u32> regs = std::vector<u32>(N, 0);
    std::vector<u32> shadow = std::vector<u32>(N, 0);
    u32 control = Track;
    std::vector<u32> mem = std::vector<u32>(M, 0);
    std::vector<Effect> log;

    void ApplyWrite(u32 method, u32 argument) {
        // Maxwell3D::ProcessShadowRam, then ProcessDirtyRegisters.
        // A write that changes neither is not an effect: the front leaves such writes out (NotExecutableRepeat).
        u32 value = argument;
        bool changed = false;
        if (MOB::Tracks(control)) {
            changed = shadow[method] != argument;
            shadow[method] = argument;
        } else if (MOB::Replays(control)) {
            value = shadow[method];
        }
        changed |= regs[method] != value;
        regs[method] = value;
        if (changed) {
            log.push_back({Effect::Write, method, value});
        }
    }
    void ApplyControl(u32 value) {
        control = value;
        log.push_back({Effect::Control, value, 0});
    }
    void ApplyMemory(u32 address, u32 value) {
        mem[address] = value;
        log.push_back({Effect::Memory, address, value});
    }
};

/// The macros: what start `start` does under code generation `generation`. Each reads memory (the FIFO DMA read, which
/// makes it eligible) and a register, and writes only its set. Start 2 writes register 4 outside its declared set {3}:
/// the escape of an unsound analysis.
template <class Read, class Memory, class Write>
void RunMacro(u32 start, u64 generation, const std::vector<u32>& params, Read&& read, Memory&& memory, Write&& write) {
    const u32 g = static_cast<u32>(generation);
    switch (start) {
    case 0: {
        const u32 r = read(params[0] % N);
        const u32 w = memory(params[1] % M);
        write(2, r + w + g);
        write(5, (w ^ params[2]) + g * 7);
        break;
    }
    case 1: {
        const u32 w = memory(params[0] % M);
        write(6, w * 3 + g);
        write(6, read(6) + 1); // reads its own write back (the back applies it at once)
        break;
    }
    case 2: {
        const u32 w = memory(params[0] % M);
        write(3, w + g);
        write(4, w + 100);
        break;
    }
    default: break;
    }
}

std::vector<u32> DeclaredWrites(u32 start) {
    switch (start) {
    case 0: return {2, 5};
    case 1: return {6};
    default: return {3};
    }
}

/// A ring entry.
struct Entry {
    enum Kind : std::uint8_t { Write, Control, Memory, Call } kind;
    u32 a{}, b{};
    std::vector<u32> params;
    std::vector<u32> writes;
};

struct World {
    explicit World(MOB::Mode mode_, u64 seed) : mode{mode_}, rng{seed} {}

    MOB::Mode mode;
    std::mt19937_64 rng;

    // The single-thread executor.
    Engine st;
    u64 st_generation = 1;

    // The back and the ring.
    Engine back;
    std::vector<Entry> ring;
    std::size_t executed = 0;  ///< entries the back ran
    std::size_t consumed = 0;  ///< what the back published (a lower bound of executed, at entry boundaries)
    struct Code {
        bool valid = false;
        u64 generation = 0;
    } code;                    ///< the back's copy (the front replaces it only once every back call ran)
    MOB::EscapeLog escapes;

    // The front.
    std::vector<u32> regs = std::vector<u32>(N, 0);
    std::vector<u32> shadow = std::vector<u32>(N, 0);
    u32 control = Track;
    u64 generation = 1;
    MOB::Ownership owner{N};
    MOB::PlanTable plans;
    MOB::FrontEscapes front_escapes;
    std::size_t waits = 0;
    std::size_t back_calls = 0;
    std::size_t mismatches = 0;
    /// False with escaping calls: between an escape and the next call the front may use a stale copy (the safety net
    /// only restores the front's agreement with the back).
    bool exact = true;

    // ---- the back
    void BackStep() {
        if (executed == ring.size()) {
            consumed = executed; // runs dry: publishes all
            return;
        }
        const Entry& e = ring[executed];
        switch (e.kind) {
        case Entry::Write: back.ApplyWrite(e.a, e.b); break;
        case Entry::Control: back.ApplyControl(e.a); break;
        case Entry::Memory: back.ApplyMemory(e.a, e.b); break;
        case Entry::Call: {
            bool escaped = false;
            RunMacro(
                e.a, code.generation, e.params, [&](u32 m) { return back.regs[m]; },
                [&](u32 address) { return back.mem[address]; },
                [&](u32 m, u32 v) {
                    escaped |= !MOB::InWriteSet(e.writes, m);
                    back.ApplyWrite(m, v);
                });
            if (escaped) {
                escapes.Note(e.a);
            }
            break;
        }
        }
        ++executed;
        // `consumed` moves in steps, as GpuSplit's (every few entries, and all when the back runs dry).
        if (executed - consumed >= 3 || executed == ring.size()) {
            consumed = executed;
        }
    }
    void BackRandom() {
        const int steps = static_cast<int>(rng() % 4);
        for (int i = 0; i < steps; ++i) {
            BackStep();
        }
    }
    void DrainAll() {
        while (consumed < ring.size()) {
            BackStep();
        }
    }
    u64 Position() const {
        return ring.size();
    }

    // ---- the front's environment (MOB::ReadRegister / PrepareWrite)
    struct Env {
        World& w;
        void Wait(u64 position, MOB::WaitReason) {
            if (w.consumed < position) {
                ++w.waits;
            }
            while (w.consumed < position) {
                w.BackStep();
            }
            // The back may run past the position before the front reads (the race the rules allow).
            const int extra = static_cast<int>(w.rng() % 3);
            for (int i = 0; i < extra; ++i) {
                w.BackStep();
            }
        }
        u32 BackRegister(u32 m) const { return w.back.regs[m]; }
        u32 BackShadow(u32 m) const { return w.back.shadow[m]; }
    };

    // ---- front operations, each mirrored on the single-thread executor
    u32 FrontRead(u32 m) {
        Env env{*this};
        return owner.Any() ? MOB::ReadRegister(owner, env, regs, m) : regs[m];
    }
    /// Maxwell3D::FrontWrite for a non-executable register: an unchanged write is left out.
    void FrontWrite(u32 m, u32 argument) {
        Env env{*this};
        const bool force = owner.Any() && MOB::PrepareWrite(owner, env, shadow, m, control);
        u32 value = argument;
        bool kept = true;
        if (MOB::Tracks(control)) {
            kept = shadow[m] == argument;
            shadow[m] = argument;
        } else if (MOB::Replays(control)) {
            value = shadow[m];
        }
        if (!force && regs[m] == value && kept) {
            return; // NotExecutableRepeat: the back would change nothing
        }
        regs[m] = value;
        ring.push_back({Entry::Write, m, argument, {}, {}});
    }

    void OpWrite(u32 m, u32 argument) {
        st.ApplyWrite(m, argument);
        FrontWrite(m, argument);
    }
    void OpRead(u32 m) {
        const u32 seen = FrontRead(m);
        if (seen != st.regs[m]) {
            ++mismatches;
        }
        if (exact) {
            CHECK(seen == st.regs[m]);
        }
    }
    void OpControl(u32 value) {
        st.ApplyControl(value);
        control = value;
        ring.push_back({Entry::Control, value, 0, {}, {}});
    }
    void OpMemory(u32 address, u32 value) {
        st.ApplyMemory(address, value);
        ring.push_back({Entry::Memory, address, value, {}, {}});
    }
    void OpCodeChange() {
        ++st_generation;
        ++generation;
    }
    void OpCall(u32 start, std::vector<u32> params) {
        RunMacro(
            start, st_generation, params, [&](u32 m) { return st.regs[m]; }, [&](u32 a) { return st.mem[a]; },
            [&](u32 m, u32 v) { st.ApplyWrite(m, v); });
        if (front_escapes.Pending(escapes)) {
            front_escapes.Handle(escapes, owner, plans, [&] {
                DrainAll();
                regs = back.regs;
                shadow = back.shadow;
            });
        }
        const MOB::Plan& plan = plans.Find(start, generation, [&] {
            MOB::Plan p;
            p.eligibility = Tegra::MacroEffects::Eligibility::Eligible;
            p.writes = DeclaredWrites(start);
            return p;
        });
        const auto route = MOB::Decide(mode, plan, plans.Demoted(start), params.size());
        if (route == MOB::Route::Back) {
            if (MOB::CodeCopyNeeded(code.valid, code.generation, generation)) {
                Env env{*this};
                if (owner.LastEnd() != 0) {
                    env.Wait(owner.LastEnd(), MOB::WaitReason::CodeGeneration);
                }
                code.valid = true;
                code.generation = generation;
            }
            ring.push_back({Entry::Call, start, 0, params, plan.writes});
            owner.MarkBack(plan.writes, control, Position());
            ++back_calls;
            return;
        }
        // On the front: registers through the rules, memory through a drain, writes as the front's.
        RunMacro(
            start, generation, params, [&](u32 m) { return FrontRead(m); },
            [&](u32 a) {
                DrainAll();
                return back.mem[a];
            },
            [&](u32 m, u32 v) { FrontWrite(m, v); });
    }

    void Finish() {
        DrainAll();
        for (u32 m = 0; m < N; ++m) {
            CHECK(FrontRead(m) == back.regs[m]);
        }
        if (exact) {
            CHECK(back.log == st.log);
            CHECK(back.regs == st.regs);
            CHECK(back.shadow == st.shadow);
        }
    }
};

void RandomRun(MOB::Mode mode, u64 seed, int ops, bool with_escapes) {
    World w{mode, seed};
    w.exact = !with_escapes;
    std::mt19937_64 rng{seed * 7919 + 1};
    const auto pick = [&](u32 n) { return static_cast<u32>(rng() % n); };
    for (int i = 0; i < ops; ++i) {
        switch (pick(12)) {
        case 0:
        case 1:
        case 2: w.OpWrite(pick(N), pick(4)); break;
        case 3:
        case 4: w.OpRead(pick(N)); break;
        case 5: w.OpControl(std::array<u32, 4>{Track, 1, Passthrough, Replay}[pick(4)]); break;
        case 6: w.OpMemory(pick(M), pick(1000)); break;
        case 7:
            if (pick(4) == 0) {
                w.OpCodeChange();
            }
            break;
        default: {
            const u32 start = with_escapes ? pick(3) : pick(2);
            w.OpCall(start, {pick(1000), pick(1000), pick(1000)});
            break;
        }
        }
        w.BackRandom();
    }
    if (with_escapes && w.front_escapes.Pending(w.escapes)) {
        w.OpCall(0, {1, 2, 3}); // the next call resynchronises
    }
    w.Finish();
    if (!with_escapes) {
        CHECK(w.mismatches == 0);
    } else if (w.escapes.count.load() != 0) {
        CHECK(w.plans.Demoted(2));
        CHECK(w.plans.DemotedCount() == 1);
        CHECK_FALSE(w.front_escapes.Pending(w.escapes));
    }
    if (mode == MOB::Mode::Off) {
        CHECK(w.back_calls == 0);
    }
}

} // namespace

TEST_CASE("macro_on_back: front reads and the back's effects equal the single-thread executor, random interleavings",
          "[macro-on-back]") {
    std::size_t waits = 0, calls = 0;
    for (u64 seed = 1; seed <= 300; ++seed) {
        RandomRun(MOB::Mode::On, seed, 300, false);
    }
    // The same with the policy off: every call on the front (the drain path), the same results.
    for (u64 seed = 1; seed <= 50; ++seed) {
        RandomRun(MOB::Mode::Off, seed, 200, false);
    }
    // The model exercised what it is for: calls on the back and waits for them.
    World w{MOB::Mode::On, 99};
    for (int i = 0; i < 200; ++i) {
        w.OpCall(static_cast<u32>(i % 2), {static_cast<u32>(i), static_cast<u32>(i * 3), 5});
        w.OpRead(2);
        w.OpWrite(6, static_cast<u32>(i));
        if (i % 17 == 0) {
            w.OpCodeChange();
        }
        if (i % 5 == 0) {
            w.OpControl(i % 10 == 0 ? Replay : Track);
        }
    }
    w.Finish();
    waits += w.waits;
    calls += w.back_calls;
    CHECK(calls == 200);
    CHECK(waits > 0);
}

TEST_CASE("macro_on_back: an escape is handled at the next call: drain, copy, demotion for good", "[macro-on-back]") {
    World w{MOB::Mode::On, 5};
    w.OpMemory(1, 40);
    w.OpCall(2, {1, 0, 0}); // writes 3 (declared) and 4 (not)
    CHECK(w.back_calls == 1);
    w.DrainAll();
    CHECK(w.escapes.count.load() == 1);
    CHECK(w.front_escapes.Pending(w.escapes));
    // The next call handles it before anything else.
    w.OpCall(0, {1, 1, 1});
    CHECK_FALSE(w.front_escapes.Pending(w.escapes));
    CHECK(w.plans.Demoted(2));
    CHECK_FALSE(w.plans.Demoted(0));
    // Every copy was taken from the drained back: only the new call's registers are the back's again.
    CHECK(w.owner.RegisterUntil(3) == 0);
    CHECK(w.owner.RegisterUntil(2) != 0);
    CHECK(w.plans.DemotedCount() == 1);
    w.OpRead(4);
    // The demoted start runs on the front from now on, even after a code change.
    w.OpCodeChange();
    const std::size_t before = w.back_calls;
    w.OpCall(2, {1, 0, 0});
    CHECK(w.back_calls == before);
    w.OpCall(0, {2, 2, 2});
    CHECK(w.back_calls == before + 1);
    w.Finish();
    CHECK(w.escapes.count.load() == 1);
}

TEST_CASE("macro_on_back: random runs with escapes end equal after the resynchronisation", "[macro-on-back]") {
    for (u64 seed = 1; seed <= 100; ++seed) {
        RandomRun(MOB::Mode::On, seed, 200, true);
    }
}

TEST_CASE("macro_on_back: ownership by ring position", "[macro-on-back]") {
    MOB::Ownership o{16};
    CHECK_FALSE(o.Any());
    CHECK(o.LastEnd() == 0);
    const std::vector<u32> writes{3, 7, 20};
    o.MarkBack(writes, Passthrough, 100);
    CHECK(o.Any());
    CHECK(o.RegisterUntil(3) == 100);
    CHECK(o.RegisterUntil(7) == 100);
    CHECK(o.RegisterUntil(20) == 0); // past the table
    CHECK(o.ShadowUntil(3) == 0);    // passthrough leaves the shadow RAM alone
    CHECK(o.LastEnd() == 100);
    o.MarkBack(std::vector<u32>{3}, Track, 150);
    CHECK(o.RegisterUntil(3) == 150);
    CHECK(o.ShadowUntil(3) == 150);
    CHECK(o.LastEnd() == 150);
    o.TakeRegister(3);
    o.TakeRegister(7);
    CHECK(o.Any()); // the shadow word of 3
    o.TakeShadow(3);
    CHECK_FALSE(o.Any());
    CHECK(o.Touched().size() == 2);
    o.ClearTouched();
    CHECK(o.Touched().empty());
    o.MarkBack(std::vector<u32>{5}, Track, 200);
    o.ClearTouched();
    CHECK(o.Touched().size() == 1); // still owned: kept
    std::vector<u32> seen;
    o.ForEachOwned([&](u32 m, u64 reg, u64 word) {
        seen.push_back(m);
        CHECK(reg == 200);
        CHECK(word == 200);
    });
    CHECK(seen == std::vector<u32>{5});
    o.Forget();
    CHECK_FALSE(o.Any());
    CHECK(o.RegisterUntil(5) == 0);
}

TEST_CASE("macro_on_back: the front's write rule by shadow mode", "[macro-on-back]") {
    struct Env {
        std::vector<std::pair<u64, MOB::WaitReason>> waits;
        void Wait(u64 p, MOB::WaitReason r) { waits.emplace_back(p, r); }
        u32 BackRegister(u32) const { return 11; }
        u32 BackShadow(u32) const { return 22; }
    };
    std::vector<u32> shadow(8, 0);
    SECTION("replay waits for a back-owned shadow word and copies it") {
        MOB::Ownership o{8};
        Env env;
        o.MarkBack(std::vector<u32>{2}, Track, 40);
        CHECK(MOB::PrepareWrite(o, env, shadow, 2, Replay));
        REQUIRE(env.waits.size() == 1);
        CHECK(env.waits[0].first == 40);
        CHECK(env.waits[0].second == MOB::WaitReason::ReplayWrite);
        CHECK(shadow[2] == 22);
        CHECK_FALSE(o.Any());
    }
    SECTION("track takes both over without waiting") {
        MOB::Ownership o{8};
        Env env;
        o.MarkBack(std::vector<u32>{2}, Track, 40);
        CHECK(MOB::PrepareWrite(o, env, shadow, 2, Track));
        CHECK(env.waits.empty());
        CHECK_FALSE(o.Any());
    }
    SECTION("passthrough takes the register over; a back-owned shadow word stays the back's") {
        MOB::Ownership o{8};
        Env env;
        o.MarkBack(std::vector<u32>{2}, Track, 40);
        CHECK(MOB::PrepareWrite(o, env, shadow, 2, Passthrough));
        CHECK(env.waits.empty());
        CHECK(o.RegisterUntil(2) == 0);
        CHECK(o.ShadowUntil(2) == 40);
        // Only the shadow word owned: passthrough compares nothing stale, track does.
        CHECK_FALSE(MOB::PrepareWrite(o, env, shadow, 2, Passthrough));
        CHECK(MOB::PrepareWrite(o, env, shadow, 2, Track));
        CHECK_FALSE(o.Any());
    }
    SECTION("nothing owned: nothing to do") {
        MOB::Ownership o{8};
        Env env;
        CHECK_FALSE(MOB::PrepareWrite(o, env, shadow, 2, Replay));
        CHECK(env.waits.empty());
    }
    SECTION("a read waits for the register's last back call and takes it") {
        MOB::Ownership o{8};
        Env env;
        std::vector<u32> regs(8, 0);
        o.MarkBack(std::vector<u32>{4}, Passthrough, 70);
        CHECK(MOB::ReadRegister(o, env, regs, 4) == 11);
        REQUIRE(env.waits.size() == 1);
        CHECK(env.waits[0].first == 70);
        CHECK(env.waits[0].second == MOB::WaitReason::RegisterRead);
        CHECK(MOB::ReadRegister(o, env, regs, 4) == 11);
        CHECK(env.waits.size() == 1);
    }
}

TEST_CASE("macro_on_back: plans, routing and the code copy", "[macro-on-back]") {
    namespace ME = Tegra::MacroEffects;
    ME::Effects effects;
    effects.methods = {0x154, 0x155, 0x158, 0x556, 0x2000};
    const auto plan = MOB::MakePlan(effects, {ME::Eligibility::Eligible, 0}, 0x1000);
    CHECK(plan.writes == std::vector<u32>{0x556});
    const auto refused = MOB::MakePlan(effects, {ME::Eligibility::NotBackWritable, 0x200}, 0x1000);
    CHECK(refused.writes.empty());
    CHECK(refused.refused == 0x200);

    CHECK(MOB::Decide(MOB::Mode::On, plan, false, 3) == MOB::Route::Back);
    CHECK(MOB::Decide(MOB::Mode::Verify, plan, false, 3) == MOB::Route::Back);
    CHECK(MOB::Decide(MOB::Mode::Off, plan, false, 3) == MOB::Route::Front);
    CHECK(MOB::Decide(MOB::Mode::On, plan, true, 3) == MOB::Route::Front);
    CHECK(MOB::Decide(MOB::Mode::On, refused, false, 3) == MOB::Route::Front);
    CHECK(MOB::Decide(MOB::Mode::On, plan, false, MOB::MaxParameters) == MOB::Route::Back);
    CHECK(MOB::Decide(MOB::Mode::On, plan, false, MOB::MaxParameters + 1) == MOB::Route::TooManyParameters);

    CHECK(MOB::CodeCopyNeeded(false, 5, 5));
    CHECK(MOB::CodeCopyNeeded(true, 4, 5));
    CHECK_FALSE(MOB::CodeCopyNeeded(true, 5, 5));

    MOB::PlanTable table;
    int made = 0;
    const auto make = [&] {
        ++made;
        return plan;
    };
    (void)table.Find(0x142, 1, make);
    (void)table.Find(0x142, 1, make);
    CHECK(made == 1);
    (void)table.Find(0x142, 2, make); // a code change: analysed again
    CHECK(made == 2);
    table.Demote(0x142);
    (void)table.Find(0x142, 3, make);
    CHECK(table.Demoted(0x142)); // for good

    CHECK(MOB::InWriteSet(std::vector<u32>{2, 5, 9}, 5));
    CHECK_FALSE(MOB::InWriteSet(std::vector<u32>{2, 5, 9}, 4));
}

TEST_CASE("macro_on_back: verify's dry run and comparison", "[macro-on-back]") {
    const std::vector<u32> regs{0, 1, 2, 3};
    const std::vector<u32> shadow{10, 11, 12, 13};
    SECTION("the dry run applies the shadow RAM rules") {
        MOB::DryRun track{regs, shadow, Track};
        track.Write(1, 50);
        CHECK(track.Read(1) == 50);
        CHECK(track.Shadow(1) == 50);
        MOB::DryRun replay{regs, shadow, Replay};
        replay.Write(1, 50);
        CHECK(replay.Read(1) == 11);
        CHECK(replay.Shadow(1) == 11);
        MOB::DryRun pass{regs, shadow, Passthrough};
        pass.Write(1, 50);
        CHECK(pass.Read(1) == 50);
        CHECK(pass.Shadow(1) == 11);
        CHECK(pass.Read(2) == 2);
    }
    const std::vector<u32> writes{1};
    MOB::DryRun front{regs, shadow, Track};
    front.words = {7, 8};
    front.Write(1, 9);
    MOB::BackRecord back;
    back.success = true;
    back.words = {7, 8};
    back.writes = {{1, 9}};
    const auto reg = [](u32 m) { return m == 1 ? 9U : m; };
    const auto word = [](u32 m) { return m == 1 ? 9U : 10 + m; };
    CHECK(MOB::CompareCall(back, true, front, writes, Track, reg, word) == MOB::Difference::None);
    CHECK(MOB::CompareCall(back, false, front, writes, Track, reg, word) == MOB::Difference::Outcome);
    back.words = {7, 9};
    CHECK(MOB::CompareCall(back, true, front, writes, Track, reg, word) == MOB::Difference::Words);
    back.words = {7, 8};
    back.writes = {{1, 8}};
    CHECK(MOB::CompareCall(back, true, front, writes, Track, reg, word) == MOB::Difference::Writes);
    back.writes = {{1, 9}};
    CHECK(MOB::CompareCall(back, true, front, std::vector<u32>{2}, Track, reg, word) == MOB::Difference::Escape);
    const auto reg_bad = [](u32 m) { return m == 1 ? 8U : m; };
    CHECK(MOB::CompareCall(back, true, front, writes, Track, reg_bad, word) == MOB::Difference::Value);
    const auto word_bad = [](u32) { return 0U; };
    CHECK(MOB::CompareCall(back, true, front, writes, Track, reg, word_bad) == MOB::Difference::Value);
    CHECK(MOB::CompareCall(back, true, front, writes, Passthrough, reg, word_bad) == MOB::Difference::None);
}

TEST_CASE("macro_on_back: the statistics line", "[macro-on-back]") {
    MOB::Counters c;
    c.calls.store(2'800);
    c.reads.store(36'000);
    c.words.store(72'000);
    c.back_ticks.store(2'000'000);
    c.waits[static_cast<std::size_t>(MOB::WaitReason::RegisterRead)].store(20);
    c.wait_ticks[static_cast<std::size_t>(MOB::WaitReason::RegisterRead)].store(100'000);
    c.mode.store(static_cast<std::uint8_t>(MOB::Mode::On));
    auto t = MOB::TakeCounters(c);
    std::string line = MOB::FormatMacroOnBack(t, 1000.0, 2.0);
    CHECK(line.starts_with("Macros run on the back (macro_on_back=on): calls 1400/s, their memory reads 18000/s "
                           "(36000 words/s), back time 1000 us/s"));
    CHECK(line.find("register read 10 50") != std::string::npos);
    CHECK(line.find("escapes so far 0, demotions so far 0") != std::string::npos);
    CHECK(line.find("verify") == std::string::npos);
    CHECK(c.calls.load() == 0); // taken
    c.mode.store(static_cast<std::uint8_t>(MOB::Mode::Verify));
    c.checks.store(10);
    c.differences[static_cast<std::size_t>(MOB::Difference::Words)].store(1);
    c.differences_total.store(3);
    t = MOB::TakeCounters(c);
    line = MOB::FormatMacroOnBack(t, 1000.0, 1.0);
    CHECK(line.find("verify: checked 10/s, differences outcome 0, read words 1, writes 0") != std::string::npos);
    CHECK(line.find("(so far 3, must be 0)") != std::string::npos);
}

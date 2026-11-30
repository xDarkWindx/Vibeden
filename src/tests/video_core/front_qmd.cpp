// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/front_qmd.h"

namespace {

using View = VideoCommon::FrontQmdView;
using Scheduler = Tegra::NativeQmdScheduler;
using Descriptor = Scheduler::Descriptor;

// A QMD 3.0 with `dependencies`, no grid, and one-word releases of `payloads` to `targets` (slot order 24, 28, 52).
Descriptor Qmd(std::uint32_t dependencies, std::vector<std::pair<std::uint64_t, std::uint32_t>> releases = {},
               bool add = false) {
    Descriptor qmd{};
    qmd[18] = 0x30;
    qmd[4] = dependencies << 14;
    const std::uint32_t bases[] = {24, 28, 52};
    for (std::size_t i = 0; i < releases.size(); ++i) {
        const auto [target, payload] = releases[i];
        qmd[bases[i]] = static_cast<std::uint32_t>(target);
        qmd[bases[i] + 1] = (1u << 23) | (1u << 30) | static_cast<std::uint32_t>((target >> 32) & 0xff) |
                            (add ? (1u << 26) : 0u);
        qmd[bases[i] + 2] = payload;
    }
    return qmd;
}
// A dependent QMD at `next` that the scheduling decrements (action 4: PCAS 7) when `qmd` completes.
void Chain(Descriptor& qmd, std::uint64_t next) {
    qmd[15] = static_cast<std::uint32_t>(next >> 8);
    qmd[16] = 1u | (4u << 1);
}

// The address space as the view reads it: identity device addresses, a QMD per address.
struct Env {
    std::map<std::uint64_t, Descriptor> memory;
    std::set<std::uint64_t> gpu_written_pages;
    std::uint64_t consumed{};
    mutable int reads{};

    std::uint64_t Consumed() const {
        return consumed;
    }
    bool Mapped(std::uint64_t, std::uint64_t) const {
        return true;
    }
    std::optional<std::uint64_t> Device(std::uint64_t address) const {
        return address;
    }
    bool Readable(std::uint64_t device) const {
        return !gpu_written_pages.contains(device >> 12);
    }
    void Read(std::uint64_t address, Descriptor& descriptor) const {
        ++reads;
        const auto it = memory.find(address);
        descriptor = it != memory.end() ? it->second : Descriptor{};
    }
};

// What the back's scheduling releases for the same signal, from the same memory.
std::vector<std::pair<std::uint64_t, std::uint32_t>> BackSignal(Scheduler& back, const Env& env, std::uint64_t address,
                                                                std::uint32_t argument) {
    std::vector<std::pair<std::uint64_t, std::uint32_t>> out;
    (void)back.Signal(
        address, argument,
        [&](std::uint64_t at, Descriptor& descriptor) {
            const auto it = env.memory.find(at);
            descriptor = it != env.memory.end() ? it->second : Descriptor{};
            return true;
        },
        [&](std::uint64_t at, std::uint32_t payload, std::uint32_t) {
            out.emplace_back(at, payload);
            return true;
        },
        [](const Descriptor&) { return true; });
    return out;
}
std::vector<std::pair<std::uint64_t, std::uint32_t>> Released(const View& view) {
    std::vector<std::pair<std::uint64_t, std::uint32_t>> out;
    for (const auto& release : view.Releases()) {
        out.emplace_back(release.gpu, release.payload);
    }
    return out;
}
bool SameState(const Scheduler& a, const Scheduler& b, std::uint64_t address) {
    const auto x = a.Inspect(address);
    const auto y = b.Inspect(address);
    return x.dependencies == y.dependencies && x.deferred == y.deferred && x.flags == y.flags;
}

constexpr std::uint64_t A = 0x10000;
constexpr std::uint64_t B = 0x10100;
constexpr std::uint64_t Word = 0x20000;
constexpr std::uint64_t G = 7; // the mappings' generation

} // namespace

TEST_CASE("FrontQmd scheduler attempt: rollback restores every state the signal changed, commit keeps them",
          "[front-qmd]") {
    Scheduler table;
    Env env;
    env.memory[A] = Qmd(1, {{Word, 5}});
    (void)BackSignal(table, env, A, 3); // loaded, waits for one dependency
    const auto before = table.Inspect(A);
    REQUIRE((before.flags & 1) != 0);
    REQUIRE(before.dependencies == 1);
    table.BeginAttempt();
    // The decrement completes A (and creates nothing else); a signal to a new address creates its state.
    CHECK(BackSignal(table, env, A, 7).size() == 1);
    (void)BackSignal(table, env, B, 12); // deferred on an unloaded QMD: a new state
    CHECK(table.StateCount() == 2);
    table.RollbackAttempt();
    CHECK(table.StateCount() == 1);
    const auto after = table.Inspect(A);
    CHECK(after.dependencies == before.dependencies);
    CHECK(after.flags == before.flags);
    // Committed, the changes stay; a later signal outside an attempt is not recorded.
    table.BeginAttempt();
    CHECK(BackSignal(table, env, A, 7).size() == 1);
    table.CommitAttempt();
    CHECK((table.Inspect(A).flags & 4) != 0);
    table.RollbackAttempt(); // nothing recorded since the commit
    CHECK((table.Inspect(A).flags & 4) != 0);
    // Copied states are the other table's.
    Scheduler copy;
    copy.CopyStatesFrom(table);
    CHECK(SameState(copy, table, A));
}

TEST_CASE("FrontQmd view: a retaken table values signals as the back runs them, from memory the back ran",
          "[front-qmd]") {
    Scheduler back;
    Env env;
    env.memory[A] = Qmd(1, {{Word, 5}});
    Descriptor b = Qmd(1, {{Word, 9}, {Word + 4, 1}}, true);
    env.memory[B] = b;
    Chain(env.memory[A], B);
    (void)BackSignal(back, env, A, 3);
    (void)BackSignal(back, env, B, 3);
    View view;
    CHECK_FALSE(view.Current());
    // Nothing valued before the table is the back's.
    CHECK(view.Value(env, A, 7, nullptr, G) == View::Result::Behind);
    view.Retake(back, 100, G);
    env.consumed = 100;
    view.BeginEntry(100);
    REQUIRE(view.Value(env, A, 7, nullptr, G) == View::Result::Valued);
    view.EndEntry(110);
    // The back runs the same signal: the same releases, in order (A's, then B's through the chain), the same table.
    const auto expected = BackSignal(back, env, A, 7);
    CHECK(Released(view) == expected);
    CHECK(expected.size() == 3);
    CHECK(view.Releases()[1].IsAdd());
    CHECK(SameState(view.Table(), back, A));
    CHECK(SameState(view.Table(), back, B));
    CHECK(view.Current());
}

TEST_CASE("FrontQmd view: a signal waits behind a write the back has not run, and the table is taken back",
          "[front-qmd]") {
    Scheduler back;
    Env env;
    env.memory[A] = Qmd(1, {{Word, 5}});
    (void)BackSignal(back, env, A, 3);
    View view;
    view.Retake(back, 100, G);
    env.consumed = 100;
    // An entry the view did not send (a gap in the positions): a write anywhere at 120.
    view.BeginEntry(120);
    view.EndEntry(130);
    CHECK(view.Value(env, A, 7, nullptr, G) == View::Result::Waited);
    CHECK(view.Releases().empty());
    CHECK(SameState(view.Table(), back, A)); // the decrement was taken back
    CHECK(env.reads == 0);
    view.NotValued();
    CHECK(view.Value(env, A, 7, nullptr, G) == View::Result::Behind);
    // The back ran everything (and the signal): the table comes back.
    (void)BackSignal(back, env, A, 7);
    view.Retake(back, 140, G);
    env.consumed = 140;
    CHECK(view.Current());
    CHECK(SameState(view.Table(), back, A));
    // A write placed over the QMD's granule also waits; one over another granule does not.
    env.memory[B] = Qmd(1, {{Word, 6}});
    (void)BackSignal(back, env, B, 3);
    view.Retake(back, 140, G);
    view.BeginEntry(140);
    view.PlaceWrite(B + 0x40, 4, 150);
    view.EndEntry(150);
    CHECK(view.Value(env, B, 7, nullptr, G) == View::Result::Waited);
    env.consumed = 150;
    view.Retake(back, 150, G);
    view.BeginEntry(150);
    view.PlaceWrite(B + 0x100, 4, 160);
    view.EndEntry(160);
    CHECK(view.Value(env, B, 7, nullptr, G) == View::Result::Valued);
    CHECK(Released(view) == (std::vector<std::pair<std::uint64_t, std::uint32_t>>{{Word, 6}}));
}

TEST_CASE("FrontQmd view: an inline QMD still queued is read from what was sent, if it is the last write there",
          "[front-qmd]") {
    Scheduler back;
    Env env;
    env.memory[A] = Qmd(1, {{Word, 1}}); // what memory holds before the inline write lands
    (void)BackSignal(back, env, A, 3);
    View view;
    view.Retake(back, 100, G);
    env.consumed = 100;
    const Descriptor sent = Qmd(1, {{Word, 2}});
    view.BeginEntry(100);
    view.PlaceInline(A, sent, 110);
    view.EndEntry(110);
    REQUIRE(view.Value(env, A, 7, nullptr, G) == View::Result::Valued);
    CHECK(Released(view) == (std::vector<std::pair<std::uint64_t, std::uint32_t>>{{Word, 2}}));
    CHECK(env.reads == 0);
    // A write over it sent after the inline QMD: neither the inline words nor memory, it waits.
    View later;
    later.Retake(back, 100, G);
    later.BeginEntry(100);
    later.PlaceInline(A, sent, 110);
    later.PlaceWrite(A + 0x20, 4, 120);
    later.EndEntry(120);
    CHECK(later.Value(env, A, 7, nullptr, G) == View::Result::Waited);
    // The signal's own inline QMD (LOAD_INLINE_QMD_DATA that launches) is read from its words.
    View own;
    own.Retake(back, 100, G);
    Descriptor launched = Qmd(0, {{Word, 3}});
    REQUIRE(own.Value(env, B, 3, &launched, G) == View::Result::Valued);
    CHECK(Released(own) == (std::vector<std::pair<std::uint64_t, std::uint32_t>>{{Word, 3}}));
}

TEST_CASE("FrontQmd view: the table is lost where the front cannot read what the back reads", "[front-qmd]") {
    Scheduler back;
    Env env;
    env.memory[A] = Qmd(1, {{Word, 5}});
    (void)BackSignal(back, env, A, 3);
    SECTION("a page the GPU wrote") {
        View view;
        view.Retake(back, 100, G);
        env.consumed = 100;
        env.gpu_written_pages.insert(A >> 12);
        CHECK(view.Value(env, A, 7, nullptr, G) == View::Result::Unreadable);
        CHECK_FALSE(view.Current());
        CHECK(SameState(view.Table(), back, A));
    }
    SECTION("the mappings changed since the table was the back's") {
        View view;
        view.Retake(back, 100, G);
        env.consumed = 100;
        CHECK(view.Value(env, A, 7, nullptr, G + 2) == View::Result::Mappings);
        CHECK_FALSE(view.Current());
    }
    SECTION("a release of the signal writes into a QMD it reads later") {
        // A releases into B, then decrements it: the back reads B after A's release landed there.
        env.memory[B] = Qmd(1, {{Word, 6}});
        (void)BackSignal(back, env, B, 3);
        Descriptor a = Qmd(1, {{B + 0x68, 0x77}});
        Chain(a, B);
        env.memory[A] = a;
        Scheduler reloaded;
        (void)BackSignal(reloaded, env, A, 3);
        (void)BackSignal(reloaded, env, B, 3);
        View view;
        view.Retake(reloaded, 100, G);
        env.consumed = 100;
        CHECK(view.Value(env, A, 7, nullptr, G) == View::Result::ReleasedInto);
        CHECK_FALSE(view.Current());
        CHECK(SameState(view.Table(), reloaded, A));
        CHECK(SameState(view.Table(), reloaded, B));
    }
    SECTION("lost, then the engine context changed: retaken") {
        View view;
        view.Retake(back, 100, G);
        view.Lose();
        CHECK(view.Value(env, A, 7, nullptr, G) == View::Result::Behind);
        view.Retake(back, 100, G);
        env.consumed = 100;
        CHECK(view.Value(env, A, 7, nullptr, G) == View::Result::Valued);
    }
}

TEST_CASE("FrontQmd view: uploads are placed by range, or anywhere when the range is unknown", "[front-qmd]") {
    Scheduler back;
    Env env;
    env.memory[A] = Qmd(1, {{Word, 5}});
    (void)BackSignal(back, env, A, 3);
    View view;
    view.Retake(back, 100, G);
    env.consumed = 100;
    view.BeginEntry(100);
    view.BeginUpload(std::pair<std::uint64_t, std::uint64_t>{0x30000, 0x30100});
    view.PlaceUpload(110);
    view.EndEntry(110);
    CHECK(view.Value(env, A, 7, nullptr, G) == View::Result::Valued); // another granule
    View unknown;
    unknown.Retake(back, 100, G);
    unknown.BeginEntry(100);
    unknown.BeginUpload(std::nullopt);
    unknown.PlaceUpload(110);
    unknown.EndEntry(110);
    CHECK(unknown.Value(env, A, 7, nullptr, G) == View::Result::Waited);
    env.consumed = 110;
    unknown.Retake(back, 110, G);
    CHECK(unknown.Value(env, A, 7, nullptr, G) == View::Result::Valued);
}

TEST_CASE("NativeQmdScheduler CopyStatesFrom: incremental sync handles local mutations, rollbacks, overflow and source changes",
          "[front-qmd]") {
    Env env;
    Scheduler back;
    View view;

    env.memory[A] = Qmd(1, {{Word, 1}});
    (void)BackSignal(back, env, A, 3);
    view.Retake(back, 10, G);
    CHECK(SameState(view.Table(), back, A));

    // Mutate local table via speculative front signal, then retake a second back signal at B:
    // the local mutation at A must revert to back's state while B updates incrementally.
    env.memory[A] = Qmd(1, {{Word, 99}});
    env.consumed = 10;
    CHECK(view.Value(env, A, 7, nullptr, G) == View::Result::Valued);

    env.memory[B] = Qmd(2, {{Word, 2}});
    (void)BackSignal(back, env, B, 3);
    view.Retake(back, 20, G);
    CHECK(SameState(view.Table(), back, A));
    CHECK(SameState(view.Table(), back, B));

    // Exceed kRecentSize (4096) mutations on back to verify full-copy fallback.
    for (std::uint64_t i = 0; i < 4200; ++i) {
        const std::uint64_t addr = 0x50000 + i * 0x100;
        env.memory[addr] = Qmd(1, {{Word, static_cast<std::uint32_t>(i)}});
        (void)BackSignal(back, env, addr, 3);
    }
    view.Retake(back, 30, G);
    CHECK(view.Table().StateCount() == back.StateCount());
    CHECK(SameState(view.Table(), back, 0x50000 + 4199 * 0x100));

    // Switching to another Scheduler instance must do a full copy, not stale incremental delta.
    Scheduler other;
    constexpr std::uint64_t C = 0x30000;
    env.memory[C] = Qmd(1, {{Word, 77}});
    (void)BackSignal(other, env, C, 3);
    view.Retake(other, 40, G);
    CHECK(view.Table().StateCount() == other.StateCount());
    CHECK(SameState(view.Table(), other, C));
}

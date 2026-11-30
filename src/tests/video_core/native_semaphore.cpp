// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "common/common_types.h"
#include "video_core/native_semaphore.h"
#include "video_core/native_qmd.h"
#include "video_core/native_vprs.h"

TEST_CASE("Native semaphore predicates require the actual producer value", "[native-gpu]") {
    const Tegra::NativeSemaphoreWait equal{0x1000, 840, 1};
    REQUIRE_FALSE(equal.Matches(0));
    REQUIRE_FALSE(equal.Matches(839));
    REQUIRE(equal.Matches(840));
    REQUIRE_FALSE(equal.Matches(841));
    const Tegra::NativeSemaphoreWait gequal{0x1000, 840, 4};
    REQUIRE_FALSE(gequal.Matches(0));
    REQUIRE_FALSE(gequal.Matches(839));
    REQUIRE(gequal.Matches(840));
    REQUIRE(gequal.Matches(841));
    const Tegra::NativeSemaphoreWait mask{0x1000, 0x24, 8};
    REQUIRE_FALSE(mask.Matches(0));
    REQUIRE_FALSE(mask.Matches(0x10));
    REQUIRE(mask.Matches(4));
    REQUIRE(mask.Matches(0x20));
    REQUIRE_FALSE(Tegra::NativeSemaphoreWait::Supported(0));
    REQUIRE_FALSE(Tegra::NativeSemaphoreWait::Supported(2));
    REQUIRE_FALSE(Tegra::NativeSemaphoreWait{0x1000, 0, 2}.Matches(0));
}

TEST_CASE("Native channels resume in dependency order without completing blocked work", "[native-gpu]") {
    const std::array<size_t, 3> channels{0, 1, 2};
    std::array<std::optional<Tegra::NativeSemaphoreWait>, 3> waits{
        Tegra::NativeSemaphoreWait{0x1000, 1, 4},
        Tegra::NativeSemaphoreWait{0x2000, 1, 1},
        Tegra::NativeSemaphoreWait{0x3000, 1, 4},
    };
    std::array<u32, 3> words{};
    std::array<u32, 3> following_commands{};
    std::vector<size_t> order;
    const auto ready = [&](size_t channel) {
        return waits[channel] && waits[channel]->Matches(words[channel]);
    };
    const auto dispatch = [&](size_t channel) {
        REQUIRE(ready(channel));
        waits[channel].reset();
        ++following_commands[channel];
        order.push_back(channel);
        if (channel) words[channel - 1] = 1;
    };
    REQUIRE(Tegra::ResumeReadyNativeChannels(channels, ready, dispatch) == 0);
    REQUIRE(order.empty());
    REQUIRE(following_commands == std::array<u32, 3>{0, 0, 0});
    // A real independent producer releases the last channel. Its remaining
    // FIFO commands release the next channel, then the original consumer.
    words[2] = 1;
    REQUIRE(Tegra::ResumeReadyNativeChannels(channels, ready, dispatch) == 3);
    REQUIRE(order == std::vector<size_t>{2, 1, 0});
    REQUIRE(following_commands == std::array<u32, 3>{1, 1, 1});
    REQUIRE(Tegra::ResumeReadyNativeChannels(channels, ready, dispatch) == 0);
    REQUIRE(following_commands == std::array<u32, 3>{1, 1, 1});
}

TEST_CASE("Native QMD third release wakes graphics only after its real dependency completes", "[native-gpu]") {
    Tegra::NativeQmdScheduler scheduler;
    Tegra::NativeQmdScheduler::Descriptor descriptor{};
    descriptor[4] = 0x8040; // Two dependencies.
    descriptor[18] = 0x30;
    descriptor[24] = 0x06428010;
    descriptor[25] = 0x40880029;
    descriptor[26] = 0x210;
    descriptor[52] = 0x1609b004;
    descriptor[53] = 0x40800029;
    descriptor[54] = 0x2a30;
    std::vector<std::pair<std::uint64_t, std::uint32_t>> releases;
    const auto read = [&](std::uint64_t, auto& out) { out = descriptor; return true; };
    const auto release = [&](std::uint64_t address, std::uint32_t payload) {
        releases.emplace_back(address, payload);
        return true;
    };
    REQUIRE(scheduler.Signal(0x2915fd0700ULL, 3, read, release).empty());
    REQUIRE(releases.empty());
    REQUIRE(scheduler.Signal(0x2915fd0700ULL, 7, read, release).empty());
    REQUIRE(releases.empty());
    REQUIRE(scheduler.Signal(0x2915fd0700ULL, 7, read, release).empty());
    REQUIRE(releases == std::vector<std::pair<std::uint64_t, std::uint32_t>>{
        {0x2906428010ULL, 0x210}, {0x291609b004ULL, 0x2a30}});
    REQUIRE(Tegra::NativeSemaphoreWait{0x291609b004ULL, 0x2a30, 1}.Matches(releases.back().second));
}

TEST_CASE("Invalid third QMD releases cannot publish earlier release slots", "[native-gpu]") {
    for (const std::uint32_t bad : {0x60800029U, 0x80800029U, 0x41800029U, 0x44900029U}) {
        Tegra::NativeQmdScheduler scheduler;
        Tegra::NativeQmdScheduler::Descriptor descriptor{};
        descriptor[18] = 0x30;
        descriptor[24] = 0x1000;
        descriptor[25] = 0x40800029;
        descriptor[53] = bad;
        std::uint32_t released{};
        REQUIRE_FALSE(scheduler.Signal(0x10000, 3,
            [&](std::uint64_t, auto& out) { out = descriptor; return true; },
            [&](std::uint64_t, std::uint32_t) { ++released; return true; }).empty());
        REQUIRE(released == 0);
    }
}

TEST_CASE("Shared native QMD history survives long streams without losing dependencies", "[native-gpu]") {
    using Scheduler = Tegra::NativeQmdScheduler;
    Scheduler scheduler;
    Scheduler::Descriptor descriptor{};
    descriptor[18] = 0x30;
    descriptor[24] = 0x1000;
    descriptor[25] = 0x40800000;
    descriptor[26] = 1;
    const auto read = [&](Scheduler::Address, auto& out) { out = descriptor; return true; };
    std::uint32_t releases{};
    const auto release = [&](Scheduler::Address, Scheduler::Word) { ++releases; return true; };
    constexpr Scheduler::Address deferred = 0x10000;
    constexpr Scheduler::Address completed = 0x100000;
    REQUIRE(scheduler.Signal(deferred, 12, read, release).empty());
    for (std::uint64_t index = 0; index < 8192; ++index) {
        REQUIRE(scheduler.Signal(completed + index * 256, 3, read, release).empty());
    }
    REQUIRE(releases == 8192);
    REQUIRE(scheduler.Inspect(completed).flags == 7);
    REQUIRE(scheduler.Signal(completed, 2, read, release).empty());
    REQUIRE(releases == 8192);
    REQUIRE(scheduler.Inspect(deferred).deferred == 1);
    REQUIRE(scheduler.Signal(deferred, 3, read, release).empty());
    REQUIRE(releases == 8192);
    REQUIRE(scheduler.Inspect(deferred).dependencies == 1);
    REQUIRE(scheduler.Signal(deferred, 7, read, release).empty());
    REQUIRE(releases == 8193);
    REQUIRE(scheduler.Signal(completed, 12, read, release).empty());
    REQUIRE(scheduler.Signal(completed, 3, read, release).empty());
    REQUIRE(releases == 8193);
    REQUIRE(scheduler.Signal(completed, 7, read, release).empty());
    REQUIRE(releases == 8194);
}

// docs/test-suite-health.md T1.4. The scheduler keeps every QMD identity it has seen (no pruning); the descriptor is read
// where it is used and never kept in the state; and a NEW address with the identity map full is refused before any state,
// read or release.
namespace {
using QmdScheduler = Tegra::NativeQmdScheduler;

struct QmdWorld {
    std::map<QmdScheduler::Address, QmdScheduler::Descriptor> descriptors;
    std::set<QmdScheduler::Address> unmapped;
    std::uint32_t reads{};
    std::vector<std::pair<QmdScheduler::Address, QmdScheduler::Word>> releases; // address, value
    std::vector<QmdScheduler::Word> flags;                                       // the flags of each release

    auto Read() {
        return [this](QmdScheduler::Address address, auto& out) {
            ++reads;
            if (unmapped.contains(address)) return false;
            out = descriptors.at(address);
            return true;
        };
    }
    auto Release() {
        return [this](QmdScheduler::Address address, QmdScheduler::Word value, QmdScheduler::Word release_flags) {
            releases.emplace_back(address, value);
            flags.push_back(release_flags);
            return true;
        };
    }
    /// A QMD 3.0 with no dependencies and one release at `target` (summing when `add`).
    static QmdScheduler::Descriptor Plain(QmdScheduler::Word target, QmdScheduler::Word payload, bool add = false) {
        QmdScheduler::Descriptor descriptor{};
        descriptor[18] = 0x30;
        descriptor[24] = target;
        descriptor[25] = 0x40800000 | (add ? 0x04000000U : 0U);
        descriptor[26] = payload;
        return descriptor;
    }
};

constexpr QmdScheduler::Word Count(QmdScheduler::Word action, QmdScheduler::Word count = 1) {
    return action | ((count - 1) << 14);
}
} // namespace

TEST_CASE("Native QMD dependency signals on a completed QMD only move its deferred count", "[native-gpu]") {
    for (const QmdScheduler::Word signal : {7U, 12U}) {
        INFO("signal action " << signal);
        QmdWorld world;
        world.descriptors[0x10000] = QmdWorld::Plain(0x1000, 5);
        QmdScheduler scheduler;
        REQUIRE(scheduler.Signal(0x10000, 3, world.Read(), world.Release()).empty());
        REQUIRE(world.reads == 2); // load, then the fetch at execution
        REQUIRE(world.releases.size() == 1);
        REQUIRE(scheduler.Inspect(0x10000).flags == 7);
        // 7 subtracts and 12 adds a dependency; on a completed state both only accumulate in `deferred`.
        REQUIRE(scheduler.Signal(0x10000, signal, world.Read(), world.Release()).empty());
        const std::int32_t expected = signal == 7 ? -1 : 1;
        REQUIRE(scheduler.Inspect(0x10000).deferred == expected);
        REQUIRE(scheduler.Inspect(0x10000).flags == 7); // still loaded, scheduled and completed
        // Action 2 neither rereads nor executes a state that is already loaded.
        REQUIRE(scheduler.Signal(0x10000, 2, world.Read(), world.Release()).empty());
        REQUIRE(world.reads == 2);
        REQUIRE(world.releases.size() == 1);
        REQUIRE(scheduler.Inspect(0x10000).deferred == expected);
        REQUIRE(scheduler.Inspect(0x10000).flags == 7);
        // Action 3 rereads and folds the deferred count into the dependencies.
        const auto result = scheduler.Signal(0x10000, 3, world.Read(), world.Release());
        REQUIRE(world.reads == 3);
        REQUIRE(scheduler.Inspect(0x10000).deferred == 0);
        REQUIRE(scheduler.Inspect(0x10000).dependencies == expected);
        REQUIRE(scheduler.Inspect(0x10000).flags == 3); // loaded and scheduled, not completed
        REQUIRE(world.releases.size() == 1);
        if (signal == 7) {
            REQUIRE(result == "QMD dependency underflow");
        } else {
            REQUIRE(result.empty()); // one dependency outstanding: it waits
        }
    }
}

TEST_CASE("Native QMD signals before the first load wait in deferred and fold in at the first action 3", "[native-gpu]") {
    QmdWorld world;
    world.descriptors[0x20000] = QmdWorld::Plain(0x1000, 5);
    QmdScheduler scheduler;
    REQUIRE(scheduler.Signal(0x20000, 12, world.Read(), world.Release()).empty());
    REQUIRE(scheduler.Signal(0x20000, 12, world.Read(), world.Release()).empty());
    REQUIRE(world.reads == 0);
    REQUIRE(scheduler.Inspect(0x20000).deferred == 2);
    REQUIRE(scheduler.Inspect(0x20000).flags == 0);
    REQUIRE(scheduler.Signal(0x20000, 3, world.Read(), world.Release()).empty());
    REQUIRE(scheduler.Inspect(0x20000).dependencies == 2);
    REQUIRE(world.releases.empty());
    REQUIRE(scheduler.Signal(0x20000, Count(7, 2), world.Read(), world.Release()).empty());
    REQUIRE(world.releases.size() == 1);
    REQUIRE(scheduler.Inspect(0x20000).flags == 7);
}

TEST_CASE("Native QMD action 3 that cannot reread a completed QMD fails and keeps it completed", "[native-gpu]") {
    QmdWorld world;
    world.descriptors[0x30000] = QmdWorld::Plain(0x1000, 5);
    QmdScheduler scheduler;
    REQUIRE(scheduler.Signal(0x30000, 3, world.Read(), world.Release()).empty());
    REQUIRE(world.releases.size() == 1);
    world.unmapped.insert(0x30000);
    REQUIRE(scheduler.Signal(0x30000, 3, world.Read(), world.Release()) == "unmapped QMD");
    REQUIRE(scheduler.Inspect(0x30000).flags == 7); // the identity survives the failed reread
    world.unmapped.clear();
    const std::uint32_t reads = world.reads;
    REQUIRE(scheduler.Signal(0x30000, 2, world.Read(), world.Release()).empty());
    REQUIRE(world.reads == reads);
    REQUIRE(world.releases.size() == 1); // action 2 after the failure does not run it again
}

TEST_CASE("Native QMD history limit refuses new addresses before any effect and never reruns known ones", "[native-gpu]") {
    constexpr QmdScheduler::Address a = 0x40000, b = 0x50000, c = 0x60000, d = 0x70000;
    QmdWorld world;
    // A releases by SUMMING and chains B (action 3 on B); the sum is an accumulating effect.
    world.descriptors[a] = QmdWorld::Plain(0x2000, 7, true);
    world.descriptors[a][15] = static_cast<QmdScheduler::Word>(b >> 8);
    world.descriptors[a][16] = 1 | (3U << 1);
    world.descriptors[b] = QmdWorld::Plain(0x3000, 9);
    world.descriptors[c] = QmdWorld::Plain(0x4000, 11);
    world.descriptors[d] = QmdWorld::Plain(0x5000, 13);
    QmdScheduler scheduler(2);
    // Before the limit: A is accepted (1 identity) and its chained B too (2 identities = the limit).
    REQUIRE(scheduler.Signal(a, 3, world.Read(), world.Release()).empty());
    REQUIRE(world.releases.size() == 2);
    REQUIRE(world.flags[0] & (1U << 26)); // A's release is a sum
    REQUIRE(scheduler.Inspect(a).flags == 7);
    REQUIRE(scheduler.Inspect(b).flags == 7);
    // At the limit: a NEW address is refused with nothing read, created or released ...
    const std::uint32_t reads = world.reads;
    REQUIRE(scheduler.Signal(c, 3, world.Read(), world.Release()) == "QMD history limit");
    REQUIRE(world.reads == reads);
    REQUIRE(world.releases.size() == 2);
    REQUIRE(scheduler.Inspect(c).flags == 0);
    // ... and again: the refusal must not have created the identity.
    REQUIRE(scheduler.Signal(c, 3, world.Read(), world.Release()) == "QMD history limit");
    REQUIRE(scheduler.Signal(d, 12, world.Read(), world.Release()) == "QMD history limit");
    REQUIRE(scheduler.Inspect(d).deferred == 0);
    // After the limit: known addresses keep their identity: action 2 does not rerun A (no second sum, no second chain).
    REQUIRE(scheduler.Signal(a, 2, world.Read(), world.Release()).empty());
    REQUIRE(world.reads == reads);
    REQUIRE(world.releases.size() == 2);
    // They still take dependency signals and a deliberate action 3.
    REQUIRE(scheduler.Signal(a, 12, world.Read(), world.Release()).empty());
    REQUIRE(scheduler.Inspect(a).deferred == 1);
    // A deliberate action 3 on a known address still reloads and runs it again (that is the instruction, not history loss).
    REQUIRE(scheduler.Signal(b, 3, world.Read(), world.Release()).empty());
    REQUIRE(world.releases.size() == 3);
    REQUIRE(world.releases.back().second == 9);
}

TEST_CASE("Native QMD history limit refuses a chained new QMD after the first one's effects", "[native-gpu]") {
    constexpr QmdScheduler::Address a = 0x40000, b = 0x50000;
    QmdWorld world;
    world.descriptors[a] = QmdWorld::Plain(0x2000, 7);
    world.descriptors[a][15] = static_cast<QmdScheduler::Word>(b >> 8);
    world.descriptors[a][16] = 1 | (3U << 1);
    world.descriptors[b] = QmdWorld::Plain(0x3000, 9);
    QmdScheduler scheduler(1);
    // A fits; its chained B is new with the map full: A's own release already happened, B's did not.
    REQUIRE(scheduler.Signal(a, 3, world.Read(), world.Release()) == "QMD history limit");
    REQUIRE(world.releases.size() == 1);
    REQUIRE(world.releases[0].first == (QmdScheduler::Address{0x2000}));
    REQUIRE(scheduler.Inspect(b).flags == 0);
}

TEST_CASE("Native VPRS gating checks every table without interpreting reserved control bits", "[native-gpu]") {
    std::array<u32,16> controls{};
    REQUIRE(Tegra::NativeVprsEnabledTables(controls) == 0);
    controls.fill(0xfffffffe);
    REQUIRE(Tegra::NativeVprsEnabledTables(controls) == 0);
    for (u32 table = 0; table < controls.size(); ++table) {
        controls[table] |= 1;
        REQUIRE(Tegra::NativeVprsEnabledTables(controls) == (1U << table));
        controls[table] &= ~1U;
    }
    controls[0] |= 1;
    controls[15] |= 1;
    REQUIRE(Tegra::NativeVprsEnabledTables(controls) == 0x8001);
}

TEST_CASE("Native VPRS full-rate fallback preserves coverage and rejects side-effect changes", "[native-gpu]") {
    std::array<u32,16> controls{}, rates_a{}, rates_b{};
    controls[0] = controls[1] = controls[2] = 1;
    rates_a[0] = 0x55555555;
    rates_a[1] = 0x55555558;
    rates_a[2] = 0x5555555b;
    rates_b[0] = rates_b[1] = rates_b[2] = 0x55555555;
    const auto captured = Tegra::ClassifyNativeVprs(controls, rates_a, rates_b);
    REQUIRE(captured.enabled == 7);
    REQUIRE(captured.coarse == 6);
    REQUIRE(captured.unsupported == 0);
    REQUIRE(captured.AllowsFullRate(false));
    REQUIRE_FALSE(captured.AllowsFullRate(true));
    for (u32 rate = 0; rate < 16; ++rate) for (u32 index = 0; index < 16; ++index) {
        auto a = rates_a, b = rates_b;
        auto& word = index < 8 ? a[0] : b[0];
        const u32 shift = (index & 7) * 4;
        word = (word & ~(15U << shift)) | (rate << shift);
        const auto changed = Tegra::ClassifyNativeVprs(controls, a, b);
        REQUIRE(changed.AllowsFullRate(false) == (rate >= 5 && rate <= 11));
        REQUIRE((changed.unsupported & 1U) == (rate < 5 || rate > 11 ? 1U : 0U));
    }
    controls[1] = controls[2] = 0;
    REQUIRE(Tegra::ClassifyNativeVprs(controls, rates_a, rates_b).AllowsFullRate(true));
    controls.fill(0);
    rates_a.fill(0); rates_b.fill(0);
    REQUIRE(Tegra::ClassifyNativeVprs(controls, rates_a, rates_b).AllowsFullRate(true));
}

// C3-E2 (docs/draw-path-plan.md 32.20 item 2): the releases of an inline QMD read from its 64 words, against what the
// scheduler really releases when it runs that QMD.
namespace {
using Qmd = Tegra::NativeQmdScheduler::Descriptor;
// A valid QMD 3.0 with no dependency and no chain; release slot `slot` (0..2) enabled at (`address`, `payload`).
void SetRelease(Qmd& qmd, std::size_t slot, u64 address, u32 payload, bool add) {
    const u32 base = Tegra::NativeQmdScheduler::ReleaseWords[slot];
    qmd[base] = static_cast<u32>(address);
    qmd[base + 1] = static_cast<u32>(address >> 32) | (1U << 23) | (add ? (1U << 26) : 0U) | (1U << 30);
    qmd[base + 2] = payload;
}
Qmd ValidQmd() {
    Qmd qmd{};
    qmd[18] = 0x30;
    return qmd;
}
// What Signal releases for `qmd` (action 3), as (destination, payload, is_add) in call order.
std::vector<std::tuple<u64, u32, bool>> SignalReleases(const Qmd& qmd, std::string_view* error = nullptr) {
    Tegra::NativeQmdScheduler scheduler;
    std::vector<std::tuple<u64, u32, bool>> out;
    const auto result = scheduler.Signal(
        0x1000, 3, [&](u64, Qmd& descriptor) { descriptor = qmd; return true; },
        [&](u64 address, u32 payload, u32 flags) { out.emplace_back(address, payload, (flags & (1U << 26)) != 0); return true; },
        [](const auto&) { return true; });
    if (error != nullptr) {
        *error = result;
    }
    return out;
}
} // namespace

TEST_CASE("Inline QMD releases: the extraction names what the scheduler releases", "[native-gpu]") {
    {
        const auto releases = Tegra::ExtractInlineQmdReleases(Qmd{});
        CHECK_FALSE(releases.eligible); // version 0
    }
    Qmd qmd = ValidQmd();
    {
        const auto none = Tegra::ExtractInlineQmdReleases(qmd);
        CHECK(none.eligible);
        CHECK(none.count == 0);
        CHECK(SignalReleases(qmd).empty());
    }
    SetRelease(qmd, 0, 0x12'3456'7000ULL, 7, false);
    SetRelease(qmd, 1, 0x4000, 3, true);
    SetRelease(qmd, 2, 0x5008, 9, false);
    const auto releases = Tegra::ExtractInlineQmdReleases(qmd);
    REQUIRE(releases.eligible);
    REQUIRE(releases.count == 3);
    const auto expected = SignalReleases(qmd);
    REQUIRE(expected.size() == 3);
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(releases.slots[i].destination == std::get<0>(expected[i]));
        CHECK(releases.slots[i].payload == std::get<1>(expected[i]));
        CHECK(releases.slots[i].is_add == std::get<2>(expected[i]));
    }
    CHECK(releases.slots[0].destination == 0x12'3456'7000ULL);
    CHECK(releases.slots[1].is_add);
    CHECK_FALSE(releases.slots[2].is_add);
    // A middle slot disabled: the others still come out in order.
    qmd[Tegra::NativeQmdScheduler::ReleaseWords[1] + 1] = 0;
    const auto two = Tegra::ExtractInlineQmdReleases(qmd);
    REQUIRE(two.count == 2);
    CHECK(two.slots[1].destination == 0x5008);
    CHECK(SignalReleases(qmd).size() == 2);
}

TEST_CASE("Inline QMD releases: what the scheduler would not run at once is not eligible", "[native-gpu]") {
    const auto with_release = [] {
        Qmd qmd = ValidQmd();
        SetRelease(qmd, 0, 0x2000, 1, false);
        return qmd;
    };
    CHECK(Tegra::ExtractInlineQmdReleases(with_release()).eligible);
    {   // another version
        Qmd qmd = with_release();
        qmd[18] = 0x20;
        CHECK_FALSE(Tegra::ExtractInlineQmdReleases(qmd).eligible);
    }
    {   // the queue bit
        Qmd qmd = with_release();
        qmd[4] |= 0x100;
        CHECK_FALSE(Tegra::ExtractInlineQmdReleases(qmd).eligible);
    }
    {   // dependencies
        Qmd qmd = with_release();
        qmd[4] |= 1U << 14;
        CHECK_FALSE(Tegra::ExtractInlineQmdReleases(qmd).eligible);
        std::string_view error;
        CHECK(SignalReleases(qmd, &error).empty()); // it waits for its dependency: no release now
    }
    {   // a dependent QMD chained
        Qmd qmd = with_release();
        qmd[16] |= 1 | (4U << 1);
        qmd[15] = 0x30;
        CHECK_FALSE(Tegra::ExtractInlineQmdReleases(qmd).eligible);
    }
    {   // a release format the scheduler refuses (reserved bits, a width other than 32 bits, an add with a type)
        for (const u32 extra : {1U << 24, 1U << 25, 1U << 27, 1U << 28, 1U << 29}) {
            Qmd qmd = with_release();
            qmd[Tegra::NativeQmdScheduler::ReleaseWords[0] + 1] |= extra;
            INFO("extra bit " << extra);
            CHECK_FALSE(Tegra::ExtractInlineQmdReleases(qmd).eligible);
        }
        Qmd qmd = with_release();
        qmd[Tegra::NativeQmdScheduler::ReleaseWords[0] + 1] &= ~(3U << 30);
        qmd[Tegra::NativeQmdScheduler::ReleaseWords[0] + 1] |= 2U << 30;
        CHECK_FALSE(Tegra::ExtractInlineQmdReleases(qmd).eligible);
        Qmd add = ValidQmd();
        SetRelease(add, 2, 0x2000, 1, true);
        CHECK(Tegra::ExtractInlineQmdReleases(add).eligible);
        add[Tegra::NativeQmdScheduler::ReleaseWords[2] + 1] |= 1U << 20; // an add with a reduction type
        CHECK_FALSE(Tegra::ExtractInlineQmdReleases(add).eligible);
        // an invalid slot after a valid one drops the whole QMD (the scheduler validates all before any release)
        Qmd late = with_release();
        SetRelease(late, 2, 0x3000, 1, false);
        late[Tegra::NativeQmdScheduler::ReleaseWords[2] + 1] |= 1U << 25;
        CHECK_FALSE(Tegra::ExtractInlineQmdReleases(late).eligible);
        std::string_view error;
        CHECK(SignalReleases(late, &error).empty());
        CHECK(error == "unsupported QMD release format");
    }
}

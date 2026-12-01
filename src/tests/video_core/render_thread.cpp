// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 29 (PD-2 E2): video_core/render_thread.h, the render thread R, its ring and the hop that lends it
// a draw. Run by tools/frame-stats-harness (-O2, ThreadSanitizer, ASan+UBSan) and its render-thread-mutants.py.
//
// Every case declares the Channel last, so that its destructor (Stop) runs while what the packets touch is still alive.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/composite_owner.h"
#include "video_core/render_thread.h"

namespace {
namespace R = VideoCommon::RenderThread;

std::uint64_t TestClock() {
    static std::atomic<std::uint64_t> now{1000};
    return now.fetch_add(10, std::memory_order_relaxed);
}

// Two thread-locals of "E" the lent code reads and writes, as the emulator's identity slots name theirs.
thread_local int t_flag = 0;
thread_local std::uint64_t t_owner = 0;
struct FlagSlot {
    using Type = int;
    static int& Get() {
        return t_flag;
    }
};
struct OwnerSlot {
    using Type = std::uint64_t;
    static std::uint64_t& Get() {
        return t_owner;
    }
};
struct TokenSlot {
    using Type = std::uint64_t;
    static std::uint64_t& Get() {
        return VideoCommon::CompositeOwner::ThreadToken();
    }
};
using Identity = R::LentIdentity<FlagSlot, OwnerSlot, TokenSlot>;

} // namespace

TEST_CASE("render thread ring: in order, bounded, wraps around", "[render-thread]") {
    R::Ring<4> ring;
    R::Packet out;
    CHECK_FALSE(ring.TryPop(out));
    for (std::uint64_t round = 0; round < 3; ++round) {
        for (std::uint64_t i = 1; i <= 4; ++i) {
            REQUIRE(ring.TryPush(R::Packet{round * 4 + i, nullptr, nullptr, 0}));
        }
        CHECK_FALSE(ring.TryPush(R::Packet{99, nullptr, nullptr, 0}));
        CHECK(ring.Size() == 4);
        for (std::uint64_t i = 1; i <= 4; ++i) {
            REQUIRE(ring.TryPop(out));
            CHECK(out.number == round * 4 + i);
        }
        CHECK_FALSE(ring.TryPop(out));
        CHECK(ring.Size() == 0);
    }
}

TEST_CASE("render thread: a lent call runs on R and returns after it ran; numbers count up", "[render-thread]") {
    R::Counters counters;
    std::thread::id ran_on;
    bool on_render = false;
    int value = 0;
    R::Channel<8> channel{counters, &TestClock, 0};
    CHECK_FALSE(channel.Running());
    channel.Start();
    CHECK(channel.Running());
    CHECK_FALSE(channel.OnRender());
    auto call = [&] {
        ran_on = std::this_thread::get_id();
        on_render = channel.OnRender();
        ++value;
    };
    channel.LendCallable(call);
    CHECK(value == 1);
    CHECK(on_render);
    CHECK(ran_on != std::this_thread::get_id());
    CHECK(channel.Posted() == 1);
    CHECK(channel.Played() == 1);
    channel.LendCallable(call);
    CHECK(value == 2);
    CHECK(channel.Played() == 2);
    const auto s = counters.Take();
    CHECK(s.lent == 2);
    CHECK(s.in_place == 0);
    CHECK(s.high_water == 1);
    CHECK(s.hop_in != 0);
    CHECK(s.hop_out != 0);
    CHECK(s.play != 0);
    CHECK(counters.Take().lent == 0); // the window is taken
}

TEST_CASE("render thread: with the packets not stamped, the counts stay and the per-packet times say n/a",
          "[render-thread]") {
    // docs/back-thread-split-plan.md 3.38: the basic level of the statistics gives the channel its clock for E's sleeps
    // and the counts, without a stamp per packet.
    R::Counters counters;
    int value = 0;
    {
        R::Channel<8> channel{counters, &TestClock, 0, false};
        channel.Start();
        auto call = [&] { ++value; };
        channel.LendCallable(call);
        channel.LendCallable(call);
        channel.Stop();
    }
    CHECK(value == 2);
    const auto s = counters.Take();
    CHECK_FALSE(s.packets_timed);
    CHECK(s.lent == 2);
    CHECK(s.high_water == 1);
    CHECK(s.hop_in == 0);
    CHECK(s.hop_out == 0);
    CHECK(s.play == 0);
    CHECK(s.r_busy == 0);
    CHECK(s.r_idle == 0);
    const std::string line = R::FormatLine(s, 8, 1.0, 1.0);
    CHECK(line.find("packets lent 2/s") != std::string::npos);
    CHECK(line.find("post to R start n/a, R running n/a, R end to E resumed n/a; R busy n/a, idle n/a, R slept ") !=
          std::string::npos);
    // Stamped (the medium level), the same channel's line has its numbers again.
    R::Channel<8> timed{counters, &TestClock, 0};
    CHECK(counters.Take().packets_timed);
}

TEST_CASE("render thread: without a running R, and on R itself, a lend runs in place, counted", "[render-thread]") {
    R::Counters counters;
    std::thread::id ran_on;
    std::thread::id nested_on;
    std::thread::id render_id;
    R::Channel<8> channel{counters};
    auto here = [&] { ran_on = std::this_thread::get_id(); };
    channel.LendCallable(here);
    CHECK(ran_on == std::this_thread::get_id());
    CHECK(counters.in_place.load() == 1);
    channel.Start();
    auto nested = [&] {
        render_id = std::this_thread::get_id();
        auto inner = [&] { nested_on = std::this_thread::get_id(); };
        channel.LendCallable(inner); // on R: in place, no deadlock
    };
    channel.LendCallable(nested);
    CHECK(nested_on == render_id);
    CHECK(counters.in_place.load() == 2);
    channel.Stop();
    CHECK_FALSE(channel.Running());
    channel.LendCallable(here);
    CHECK(ran_on == std::this_thread::get_id());
    CHECK(counters.in_place.load() == 3);
}

TEST_CASE("render thread stress: every posted packet is played once, in order (spinning and sleeping)", "[render-thread]") {
    for (const std::uint32_t spins : {0u, 64u, R::DefaultSpins}) {
        INFO(spins);
        R::Counters counters;
        std::vector<std::uint64_t> played; // written only on R; read after Drain
        struct Item {
            std::vector<std::uint64_t>* log;
            std::uint64_t value;
        };
        constexpr std::uint64_t Count = 20000;
        std::vector<Item> items(Count);
        R::Channel<16> channel{counters, &TestClock, spins};
        channel.Start();
        for (std::uint64_t i = 0; i < Count; ++i) {
            items[i] = Item{&played, i};
            const std::uint64_t number = channel.Post(
                [](void* context) {
                    const Item& item = *static_cast<Item*>(context);
                    item.log->push_back(item.value);
                },
                &items[i]);
            REQUIRE(number == i + 1);
        }
        channel.Drain();
        REQUIRE(played.size() == Count);
        bool in_order = true;
        for (std::uint64_t i = 0; i < Count; ++i) {
            in_order = in_order && played[i] == i;
        }
        CHECK(in_order);
        const auto s = counters.Take();
        CHECK(s.posted == Count);
        CHECK(s.high_water >= 1);
        CHECK(s.high_water <= 16);
    }
}

TEST_CASE("render thread stress: E never runs while R plays a lent packet (hand-off, no lock)", "[render-thread]") {
    for (const std::uint32_t spins : {0u, R::DefaultSpins}) {
        INFO(spins);
        R::Counters counters;
        // Plain data both threads write: ThreadSanitizer reports a race unless the hand-off orders every access.
        std::uint64_t shared_plain = 0;
        std::atomic<bool> e_running{false};
        std::atomic<bool> r_running{false};
        std::atomic<std::uint64_t> overlaps{0};
        R::Channel<8> channel{counters, nullptr, spins};
        channel.Start();
        auto body = [&] {
            r_running.store(true);
            if (e_running.load()) {
                overlaps.fetch_add(1);
            }
            shared_plain += 2;
            for (int spin = 0; spin < 50; ++spin) {
                if (e_running.load()) {
                    overlaps.fetch_add(1);
                }
            }
            r_running.store(false);
        };
        constexpr int Rounds = 5000;
        for (int round = 0; round < Rounds; ++round) {
            e_running.store(true);
            if (r_running.load()) {
                overlaps.fetch_add(1);
            }
            shared_plain += 1;
            e_running.store(false);
            channel.LendCallable(body);
        }
        CHECK(overlaps.load() == 0);
        CHECK(shared_plain == 3u * Rounds);
        CHECK(counters.owner_on_e.load() == 0);
    }
}

TEST_CASE("render thread: Stop plays every packet already posted, then R exits", "[render-thread]") {
    R::Counters counters;
    std::atomic<int> played{0};
    constexpr int Count = 64;
    {
        R::Channel<8> channel{counters, nullptr, 0};
        channel.Start();
        for (int i = 0; i < Count; ++i) {
            channel.Post(
                [](void* context) {
                    std::this_thread::sleep_for(std::chrono::microseconds{20});
                    static_cast<std::atomic<int>*>(context)->fetch_add(1);
                },
                &played);
        }
        channel.Stop();
        CHECK_FALSE(channel.Running());
        CHECK(played.load() == Count);
        channel.Stop(); // idempotent
    }
    CHECK(played.load() == Count);
}

TEST_CASE("render thread: an exception on R reaches E after the park; a posted one at the next drain", "[render-thread]") {
    R::Counters counters;
    int after = 0;
    R::Channel<8> channel{counters, nullptr, 0};
    channel.Start();
    auto throwing = [] { throw std::runtime_error{"lost device"}; };
    std::string caught;
    try {
        channel.LendCallable(throwing);
    } catch (const std::runtime_error& error) {
        caught = error.what();
    }
    CHECK(caught == "lost device");
    CHECK(counters.errors.load() == 1);
    // R goes on with the next packet.
    auto fine = [&] { ++after; };
    channel.LendCallable(fine);
    CHECK(after == 1);
    // Posted packets: the first exception is kept for the drain, a second is counted as dropped.
    channel.Post([](void*) { throw std::logic_error{"first"}; }, nullptr);
    channel.Post([](void*) { throw std::logic_error{"second"}; }, nullptr);
    caught.clear();
    try {
        channel.Drain();
    } catch (const std::logic_error& error) {
        caught = error.what();
    }
    CHECK(caught == "first");
    CHECK(counters.errors.load() == 2);
    CHECK(counters.errors_dropped.load() == 1);
    channel.Drain(); // nothing kept any more
}

TEST_CASE("render thread owner checks: on R outside a packet, on E or a third thread while R plays", "[render-thread][owner-check]") {
    R::Counters counters;
    std::atomic<bool> in_packet{false};
    std::atomic<bool> release{false};
    R::Channel<8> channel{counters, nullptr, 0};
    // On R before its loop: outside any packet.
    channel.Start([](void* context) { static_cast<R::Channel<8>*>(context)->CheckOwner(); }, &channel);
    // Inside a lent packet on R, and on E between packets: clean.
    auto check = [&] { channel.CheckOwner(); };
    channel.LendCallable(check);
    channel.CheckOwner();
    // render_thread=on: E is known from its first lend; another thread with R idle races E's recording (counted).
    std::thread after_lend{[&] { CHECK(channel.CheckThirdThread()); }};
    after_lend.join();
    // A posted packet that holds R: E (not parked) and another thread call in while it plays.
    struct Hold {
        std::atomic<bool>* in_packet;
        std::atomic<bool>* release;
    } hold{&in_packet, &release};
    channel.Post(
        [](void* context) {
            Hold& h = *static_cast<Hold*>(context);
            h.in_packet->store(true);
            while (!h.release->load()) {
                std::this_thread::yield();
            }
        },
        &hold);
    while (!in_packet.load()) {
        std::this_thread::yield();
    }
    CHECK(channel.CheckOwner() == R::Channel<8>::Owner::OnE);
    channel.CheckOwner(); // twice from E, once from the third thread: the two counters are told apart
    std::thread third{[&] { CHECK(channel.CheckOwner() == R::Channel<8>::Owner::Third); }};
    third.join();
    // render_thread=on (E not parked): only the third thread is a violation.
    CHECK_FALSE(channel.CheckThirdThread()); // E
    std::thread third_on{[&] { CHECK(channel.CheckThirdThread()); }};
    third_on.join();
    release.store(true);
    channel.Drain();
    CHECK(counters.owner_on_r.load() == 1);
    CHECK(counters.owner_on_e.load() == 2);
    CHECK(counters.owner_third.load() == 3);
    // Between packets a third thread still races E, which records while R is idle: counted too.
    std::thread idle{[&] { CHECK(channel.CheckThirdThread()); }};
    idle.join();
    CHECK(counters.owner_third.load() == 4);
}

TEST_CASE("render thread lender: E is known from AdoptLender, before any lend or post; a third thread is counted then",
          "[render-thread][owner-check][render-lender]") {
    R::Counters counters;
    R::Channel<8> channel{counters, nullptr, 0};
    channel.Start();
    // E and the third thread are fresh threads (the main thread lent to earlier channels; tokens are per thread).
    // Before any thread adopted the identity there is no E: nobody is a third thread yet.
    bool third_before_e{true};
    std::thread early{[&] { third_before_e = channel.CheckThirdThread(); }};
    early.join();
    std::atomic<int> step{0};
    bool e_before{true}, e_after{false}, e_third_check{true};
    std::thread e{[&] {
        e_before = channel.OnLender();
        channel.AdoptLender(); // the rasterizer's channel bind
        e_after = channel.OnLender();
        e_third_check = channel.CheckThirdThread();
        step.store(1);
        while (step.load() != 2) {
            std::this_thread::yield();
        }
    }};
    while (step.load() != 1) {
        std::this_thread::yield();
    }
    bool third_on_lender{false}, third_lender_seen{true};
    std::thread third{[&] {
        third_lender_seen = channel.OnLender();
        third_on_lender = channel.CheckThirdThread(); // R idle, nothing posted: E records, so this races E
    }};
    third.join();
    step.store(2);
    e.join();
    CHECK_FALSE(third_before_e);
    CHECK_FALSE(e_before);
    CHECK(e_after);
    CHECK_FALSE(e_third_check);
    CHECK_FALSE(third_lender_seen);
    CHECK(third_on_lender);
    CHECK(counters.owner_third.load() == 1);
}

TEST_CASE("render thread lender: the thread that runs the methods changes (the split starts or stops), same channel",
          "[render-thread][owner-check][render-lender]") {
    R::Counters counters;
    R::Channel<8> channel{counters, nullptr, 0};
    channel.Start();
    // The rasterizer's hook, as installed with a render thread; the split calls TakeDrawThread on the new thread.
    VideoCommon::SessionLifecycle::Current().Hooks().draw_thread.context.store(&channel);
    VideoCommon::SessionLifecycle::Current().Hooks().draw_thread.function.store([](void* context) { static_cast<R::Channel<8>*>(context)->AdoptLender(); });
    std::atomic<int> step{0};
    bool front_e{false}, front_after{true}, front_third{false};
    std::thread front{[&] {
        R::TakeDrawThread(); // the front ran the methods (no split yet)
        front_e = channel.OnLender();
        step.store(1);
        while (step.load() != 2) {
            std::this_thread::yield();
        }
        // The back took the methods with no bind: the front is no longer E, and its entry is a third thread's.
        front_after = channel.OnLender();
        front_third = channel.CheckThirdThread();
        step.store(3);
        while (step.load() != 4) {
            std::this_thread::yield();
        }
        R::TakeDrawThread(); // the split stopped: the front takes the methods back after the join
        front_e = channel.OnLender();
    }};
    while (step.load() != 1) {
        std::this_thread::yield();
    }
    bool back_e{false}, back_third{true}, back_after{true};
    std::thread back{[&] {
        R::TakeDrawThread(); // the back starts
        back_e = channel.OnLender();
        back_third = channel.CheckThirdThread();
        step.store(2);
        while (step.load() != 3) {
            std::this_thread::yield();
        }
    }};
    back.join();
    step.store(4);
    front.join();
    {
        // After the stop the back's thread is gone; another thread is no E either.
        std::thread later{[&] { back_after = channel.OnLender(); }};
        later.join();
    }
    VideoCommon::SessionLifecycle::Current().Hooks().draw_thread.function.store(nullptr);
    R::TakeDrawThread(); // no hook: nothing
    CHECK(back_e);
    CHECK_FALSE(back_third);
    CHECK_FALSE(front_after);
    CHECK(front_third);
    CHECK(front_e);
    CHECK_FALSE(back_after);
    CHECK(counters.owner_third.load() == 1);
}

TEST_CASE("render thread lent identity: R runs with E's thread-locals, E gets R's changes, R keeps its own", "[render-thread]") {
    R::Counters counters;
    t_flag = 7;
    t_owner = 0x1234;
    const std::uint64_t e_token = VideoCommon::CompositeOwner::CurrentThreadToken();
    int seen_flag = 0;
    std::uint64_t seen_owner = 0;
    std::uint64_t seen_token = 0;
    std::uint64_t r_token_after = 0;
    int r_flag_after = -1;
    R::Channel<8> channel{counters, nullptr, 0};
    channel.Start([](void*) { t_flag = 100; }, nullptr);
    auto body = [&] {
        seen_flag = t_flag;
        seen_owner = t_owner;
        seen_token = VideoCommon::CompositeOwner::CurrentThreadToken();
        t_flag = 8;
    };
    Identity::Lend(channel, body);
    CHECK(seen_flag == 7);
    CHECK(seen_owner == 0x1234);
    CHECK(seen_token == e_token);
    CHECK(t_flag == 8);
    CHECK(VideoCommon::CompositeOwner::CurrentThreadToken() == e_token);
    // R's own values are back after the packet.
    auto probe = [&] {
        r_flag_after = t_flag;
        r_token_after = VideoCommon::CompositeOwner::CurrentThreadToken();
    };
    channel.LendCallable(probe);
    CHECK(r_flag_after == 100);
    CHECK(r_token_after != e_token);
    // An exception: E still gets R's changes, R still gets its own back.
    auto throwing = [&] {
        t_flag = 9;
        throw std::runtime_error{"x"};
    };
    CHECK_THROWS_AS(Identity::Lend(channel, throwing), std::runtime_error);
    CHECK(t_flag == 9);
    channel.LendCallable(probe);
    CHECK(r_flag_after == 100);
}

TEST_CASE("render thread line: the counters by name", "[render-thread]") {
    R::Counters counters;
    counters.mode.store(static_cast<std::uint8_t>(R::Mode::On));
    counters.lent.store(4000);
    counters.hop_in.store(8000);   // 2 ticks per lent draw
    counters.hop_out.store(12000); // 3
    counters.play.store(40000);    // 10
    counters.r_busy.store(400'000);
    counters.r_idle.store(600'000);
    counters.high_water.store(1);
    counters.owner_on_e.store(0);
    // ring_full and catch_up_waits: "full 0/s, E caught R up 0/s" below; their counting is the WaitPlayed case.
    const std::string line = R::FormatLine(counters.Take(), 64, 1.0, 2.0);
    CHECK(line == "Render thread (PD-2 E2, draw-path-plan 29, render_thread=on): packets lent 2000/s, packets posted 0/s, run in "
                  "place 0/s; us per lent draw: post to R start 2.00, R running 10.00, R end to E resumed 3.00; R busy "
                  "20.0%, idle 30.0%, R slept 0/s, E slept 0/s (0.0 ms/s); ring high-water 1 of 64, full 0/s, E caught R up 0/s; "
                  "exceptions rethrown on E 0, "
                  "dropped 0; owner checks (must be 0, process): on E 0, on R 0, third thread 0, draws off R 0");
    counters.owner_third.store(2);
    const auto s = counters.Take();
    CHECK(s.OwnerProblems() == 2);
    CHECK(R::FormatLine(s, 64, 1.0, 2.0).find("render_thread=on): ") != std::string::npos);
    CHECK(counters.Take().owner_third == 2); // a process total: not taken
}

TEST_CASE("render thread: a full ring and a catch-up are counted; WaitPlayed returns once R played the packet",
          "[render-thread]") {
    R::Counters counters;
    std::atomic<int> gate{0};
    std::atomic<int> runs{0};
    struct Ctx {
        std::atomic<int>* gate;
        std::atomic<int>* runs;
    } ctx{&gate, &runs};
    const auto blocked = [](void* p) {
        auto& c = *static_cast<Ctx*>(p);
        while (c.gate->load(std::memory_order_acquire) == 0) {
            std::this_thread::yield();
        }
        c.runs->fetch_add(1, std::memory_order_relaxed);
    };
    const auto open_later = [&gate] {
        return std::thread([&gate] {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            gate.store(1, std::memory_order_release);
        });
    };
    R::Channel<4> channel{counters, nullptr, 16};
    CHECK_FALSE(channel.WaitPlayed(1)); // not running: nothing to wait for
    channel.Start();
    CHECK(channel.CaughtUp());
    CHECK_FALSE(channel.OnLender());
    // R takes packet 1 and blocks in it until the gate opens; 2..5 fill the ring (capacity 4); 6 and 7 must wait for room
    // (5 may as well, when R has not taken packet 1 yet).
    std::thread releaser = open_later();
    for (int i = 0; i < 7; ++i) {
        channel.Post(blocked, &ctx);
    }
    CHECK(channel.OnLender());
    (void)channel.WaitPlayed(channel.Posted());
    CHECK(channel.Played() == channel.Posted());
    CHECK(channel.CaughtUp());
    CHECK_FALSE(channel.WaitPlayed(channel.Posted())); // already played: no wait, not counted
    releaser.join();
    R::Counters::Snapshot s = counters.Take();
    CHECK(s.ring_full >= 1);
    CHECK(s.catch_up_waits <= 1);
    // A catch-up that must wait: R is held in a packet when E asks.
    gate.store(0, std::memory_order_release);
    channel.Post(blocked, &ctx);
    CHECK_FALSE(channel.CaughtUp());
    releaser = open_later();
    CHECK(channel.WaitPlayed(channel.Posted()));
    CHECK(channel.CaughtUp());
    releaser.join();
    channel.Drain();
    CHECK(runs.load() == 8);
    s = counters.Take();
    CHECK(s.catch_up_waits == 1);
    CHECK(s.ring_full == 0);
}

TEST_CASE("render thread: a third thread waits until R played everything posted before its call (the front's drain)",
          "[render-thread]") {
    R::Counters counters;
    std::atomic<int> played{0};
    std::atomic<bool> done{false};
    R::Channel<8> channel{counters, nullptr, 32};
    CHECK_FALSE(channel.WaitForAllPosted()); // no R: nothing to wait for
    channel.Start();
    std::atomic<bool> ok{true};
    std::atomic<std::uint64_t> checks{0};
    std::thread front([&] {
        // Repeated drains while E posts: each one returns only once R played what was posted when it was called.
        while (!done.load(std::memory_order_acquire)) {
            const std::uint64_t target = channel.PostedPublished();
            (void)channel.WaitForAllPosted();
            if (channel.Played() < target) {
                ok.store(false, std::memory_order_relaxed);
            }
            checks.fetch_add(1, std::memory_order_relaxed);
        }
    });
    for (int i = 0; i < 20000; ++i) {
        channel.Post([](void* p) { static_cast<std::atomic<int>*>(p)->fetch_add(1, std::memory_order_relaxed); }, &played);
    }
    done.store(true, std::memory_order_release);
    front.join();
    CHECK(checks.load() > 0);
    CHECK(ok.load());
    CHECK(channel.PostedPublished() == 20000);
    (void)channel.WaitForAllPosted(); // E itself may ask too
    CHECK(played.load() == 20000);
    VideoCommon::SessionLifecycle::Current().Hooks().front_drain.function.store(nullptr);
    CHECK_FALSE(R::WaitForRenderAtDrain()); // no hook: nothing
}

TEST_CASE("render thread PD2-E4-B1: a shared pool is taken under its mutex by E and R; the report's window is E's",
          "[render-thread]") {
    // The pool model: a cursor and a list, as StagingBufferPool::Request mutates them.
    struct Pool {
        R::SharedGuard guard;
        std::uint64_t cursor{};
        std::uint64_t count{};
        std::uint64_t Request(std::uint64_t size) {
            const auto lock = guard.Lock();
            const std::uint64_t at = cursor;
            cursor = at + size;
            ++count;
            return at;
        }
    } pool;
    CHECK_FALSE(pool.guard.Shared());
    CHECK_FALSE(pool.guard.Lock().owns_lock()); // unshared: nothing is taken (render_thread off, lent, verify)
    pool.guard.Share();
    CHECK(pool.guard.Lock().owns_lock());
    constexpr int kEach = 200000;
    std::thread r([&] {
        for (int i = 0; i < kEach; ++i) {
            (void)pool.Request(3); // the render thread's texture uploads
        }
    });
    for (int i = 0; i < kEach; ++i) {
        (void)pool.Request(5); // E's buffer uploads
    }
    r.join();
    CHECK(pool.cursor == std::uint64_t{kEach} * 8);
    CHECK(pool.count == std::uint64_t{2} * kEach); // no request lost to the other thread
}

TEST_CASE("render thread PD2-E4-B2: one server at a time, completions in order, and no request left for a later tick",
          "[render-thread]") {
    // GPU::Impl::TickWork's shape: requesters queue under the mutex, set the flag (sequentially consistent) and tick once;
    // no other tick comes. Every request must be served by those ticks, in queue order.
    R::ExclusiveServer server;
    std::mutex queue_mutex;
    std::deque<std::uint64_t> queue;
    std::atomic<bool> pending{false};
    std::uint64_t next_request = 0; // under queue_mutex
    std::atomic<std::uint64_t> fence{0};
    std::atomic<std::uint64_t> out_of_order{0};
    const auto tick = [&] {
        if (!pending.load(std::memory_order_acquire)) {
            return;
        }
        server.ServeUntilEmpty(
            [&] {
                std::unique_lock lock{queue_mutex};
                while (!queue.empty()) {
                    const std::uint64_t request = queue.front();
                    queue.pop_front();
                    lock.unlock();
                    if (fence.load(std::memory_order_acquire) != request) {
                        out_of_order.fetch_add(1, std::memory_order_relaxed);
                    }
                    std::this_thread::yield();
                    fence.fetch_add(1, std::memory_order_release);
                    lock.lock();
                }
                pending.store(false, std::memory_order_relaxed);
                lock.unlock();
                // The window the reviewer's probe hit: the queue looked empty, the server is not let go yet.
                for (int i = 0; i < 4; ++i) {
                    std::this_thread::yield();
                }
            },
            [&] { return pending.load(std::memory_order_seq_cst); });
    };
    constexpr int kThreads = 4;
    constexpr int kEach = 3000;
    std::vector<std::thread> requesters;
    for (int t = 0; t < kThreads; ++t) {
        requesters.emplace_back([&] {
            for (int i = 0; i < kEach; ++i) {
                {
                    std::scoped_lock lock{queue_mutex};
                    queue.push_back(next_request++);
                    pending.store(true, std::memory_order_seq_cst);
                }
                tick(); // the request's only tick
            }
        });
    }
    for (auto& thread : requesters) {
        thread.join();
    }
    CHECK(fence.load() == std::uint64_t{kThreads} * kEach); // nothing left waiting for a tick that never comes
    CHECK(out_of_order.load() == 0);
    CHECK(queue.empty());

    // The window itself, step by step: the server found the queue empty and has not let go; a request comes and its
    // only tick finds the server busy. The server must serve it before it returns.
    R::ExclusiveServer window_server;
    std::atomic<int> step{0};
    std::atomic<bool> window_pending{false};
    int served = 0;
    bool second_request = false;
    std::thread server_thread([&] {
        window_server.ServeUntilEmpty(
            [&] {
                if (second_request) {
                    ++served; // the request that came in the window
                    window_pending.store(false);
                    return;
                }
                window_pending.store(false);
                step.store(1); // queue empty, server still held
                while (step.load() != 2) {
                    std::this_thread::yield();
                }
            },
            [&] { return window_pending.load(std::memory_order_seq_cst); });
    });
    while (step.load() != 1) {
        std::this_thread::yield();
    }
    second_request = true;
    window_pending.store(true, std::memory_order_seq_cst);
    bool ticked = false;
    window_server.ServeUntilEmpty([&] { ticked = true; }, [] { return false; }); // finds the server busy
    CHECK_FALSE(ticked);
    step.store(2);
    server_thread.join();
    CHECK(served == 1);
}

TEST_CASE("render thread PD2-E4-B3: no submission between E's stamp and the post; a held one waits for E", "[render-thread]") {
    // The tick advances only on a submission. E reads it when it stamps and again at the post: the two must agree, or
    // the stamped tick could complete before the posted draw's commands exist.
    R::SubmitGate gate;
    std::atomic<std::uint64_t> tick{1};
    std::atomic<std::uint64_t> moved_under_e{0};
    std::atomic<std::uint64_t> submits{0};
    std::atomic<bool> stop{false};
    std::thread r([&] {
        while (!stop.load(std::memory_order_relaxed)) {
            if (gate.TryBeginSubmit()) {
                std::this_thread::yield(); // a submission takes a while: E must not start stamping meanwhile
                tick.fetch_add(1, std::memory_order_seq_cst);
                submits.fetch_add(1, std::memory_order_relaxed);
                gate.EndSubmit();
            }
        }
    });
    for (int draw = 0; draw < 20000; ++draw) {
        gate.BeginPrepare();
        CHECK(gate.Preparing());
        const std::uint64_t stamped = tick.load(std::memory_order_seq_cst);
        for (int work = 0; work < 8; ++work) {
            std::this_thread::yield();
        }
        if (tick.load(std::memory_order_seq_cst) != stamped) {
            moved_under_e.fetch_add(1, std::memory_order_relaxed);
        }
        gate.EndPrepare();
    }
    stop.store(true);
    r.join();
    CHECK(moved_under_e.load() == 0);
    CHECK(submits.load() > 0); // R did submit between E's draws
    CHECK_FALSE(gate.Preparing());
}

TEST_CASE("render thread PD2-E4-B3: a stamped tick is not free before the recording that uses it, whatever submits",
          "[render-thread]") {
    // The reviewer's interleaving: E stamps staging with tick 5 for packet n and posts; the render thread, still on an
    // earlier packet, submits tick 5 (an ASTC flush, a query Finish) before it records packet n, which lands in tick 6.
    R::CappedTicks ticks;
    std::uint64_t completed = 0; // the device's completed tick
    const auto complete = [&](std::uint64_t tick) { return completed >= tick; };
    // Tick 0 was never stamped: free before any cap (a fresh query bank at the first clear of a session).
    CHECK(ticks.Free(0, complete));
    CHECK_FALSE(ticks.Free(1, complete));
    ticks.Publish(3); // a caught-up moment before E's stamp
    CHECK(ticks.Free(0, complete)); // armed, cap not complete: tick 0 still free (never stamped)
    const std::uint64_t stamped = 5;
    completed = 5; // R's early submission completed tick 5
    CHECK_FALSE(ticks.Free(stamped, complete)); // packet n is not recorded: the staging stays
    // R plays packet n in tick 6; caught up (nothing posted after, E not preparing) it publishes the open tick.
    ticks.Publish(6);
    CHECK_FALSE(ticks.Free(stamped, complete)); // tick 6 (the recording) has not completed
    completed = 6;
    CHECK(ticks.Free(stamped, complete));
    // A stamp at the cap itself waits for the next cap (it may have been made after the publication).
    CHECK_FALSE(ticks.Free(6, complete));
    // Caps only move forward.
    ticks.Publish(4);
    CHECK(ticks.Cap() == 6);
}

TEST_CASE("render thread PD2-E4-B2: the lock marker follows every cache lock; a wait for R under one is the alarm",
          "[render-thread]") {
    // The marker is what every wait for R asks (GateOnEngine, the stream guard, the catch-ups, the slot wait).
    CHECK_FALSE(R::CacheLockMark::Held());
    {
        const R::CacheLockMark buffer_lock;
        CHECK(R::CacheLockMark::Held());
        {
            const R::CacheLockMark texture_lock;
            CHECK(R::CacheLockMark::Held());
        }
        CHECK(R::CacheLockMark::Held());
        bool other_thread_held = true;
        std::thread([&] { other_thread_held = R::CacheLockMark::Held(); }).join();
        CHECK_FALSE(other_thread_held); // per thread
    }
    CHECK_FALSE(R::CacheLockMark::Held());

    // The scatter with a query drain pending (model): R's packet takes the buffer mutex (the drain reaching ShouldFlush);
    // E posted it and must record the scatter after it. E waits only after releasing the mutex: no deadlock, no alarm.
    R::Counters counters;
    std::mutex buffer_mutex;
    std::atomic<int> alarms{0};
    std::atomic<bool> drained{false};
    const auto wait_for_render = [&](auto& channel) {
        if (R::CacheLockMark::Held()) {
            alarms.fetch_add(1); // NoteWaitInsideHalf
        }
        (void)channel.WaitPlayed(channel.Posted());
    };
    std::pair<std::mutex*, std::atomic<bool>*> drain_context{&buffer_mutex, &drained};
    R::Channel<8> channel{counters, nullptr, 32};
    channel.Start();
    {
        std::scoped_lock lock{buffer_mutex};
        const R::CacheLockMark mark;
        channel.Post(
            [](void* p) {
                auto& ctx = *static_cast<std::pair<std::mutex*, std::atomic<bool>*>*>(p);
                std::scoped_lock drain{*ctx.first}; // the query drain
                ctx.second->store(true);
            },
            &drain_context);
        // HasStorageScatter: true. The rule: no wait here.
    }
    wait_for_render(channel); // the catch-up, unlocked
    {
        std::scoped_lock lock{buffer_mutex};
        const R::CacheLockMark mark;
        CHECK(drained.load()); // the scatter is recorded after the draw
    }
    channel.Drain();
    CHECK(alarms.load() == 0);
    // The alarm itself: a wait taken under a marked lock counts.
    {
        const R::CacheLockMark mark;
        wait_for_render(channel);
    }
    CHECK(alarms.load() == 1);
}

TEST_CASE("render thread PD2-E4-B3: retirement pressure with the tick at the cap progresses where a cap can move, and "
          "defers inside E's half (model)",
          "[render-thread]") {
    // Scheduler::Wait's rule under render_thread=on: a tick at or past the cap first lets the calling thread move the cap
    // (ProgressCap: E caught up and not preparing, or R in a lent packet), then waits for max(tick, cap), flushing the
    // open tick. MultiRangeBufferCache::RetireEntry loops Wait(oldest) + drain while its queue is at the limit.
    struct Model {
        R::CappedTicks ticks;
        std::uint64_t current = 10;   // the open tick
        std::uint64_t completed = 9;  // the GPU's
        void Wait(std::uint64_t tick, bool can_publish) {
            if (tick >= ticks.Cap() && can_publish) {
                ticks.Publish(current);
            }
            tick = (std::max)(tick, ticks.Cap());
            if (tick >= current) {
                ++current; // Flush: the open tick is submitted
            }
            completed = (std::max)(completed, tick); // the wait returns once it completed
        }
        bool Free(std::uint64_t tick) {
            return ticks.Free(tick, [&](std::uint64_t cap) { return completed >= cap; });
        }
    };
    // The reviewer's case: the oldest retired entry was stamped at the cap.
    Model lent;
    lent.ticks.Publish(10);
    const std::uint64_t oldest = 10;
    int rounds = 0;
    while (!lent.Free(oldest) && rounds < 10) {
        lent.Wait(oldest, true); // R in a lent packet, E parked: it may publish
        ++rounds;
    }
    CHECK(lent.Free(oldest));
    CHECK(rounds <= 2);
    // Inside E's half nothing may move the cap: the same loop would not progress (what RetireEntry did before), so the
    // half defers the retirement instead of waiting (MultiRangeBufferCache::defer_waits).
    Model half;
    half.ticks.Publish(10);
    rounds = 0;
    while (!half.Free(oldest) && rounds < 5) {
        half.Wait(oldest, false);
        ++rounds;
    }
    CHECK_FALSE(half.Free(oldest));
    CHECK(rounds == 5);
}

TEST_CASE("render thread PD2-E4-B3: a Finish on the last posted packet before its replay publishes no cap",
          "[render-thread][render-cap-b3]") {
    // The reviewer's order: E stamps tick 5 for packet n (the last posted) and posts. R plays n: PrepareCounter, under
    // pressure, Finishes (submits tick 5, waits) before n's replay, and the wait asks whether R may publish its open tick
    // (6). If it did, tick 6 completing would free tick 5's staging before n's commands, recorded later, exist.
    R::CappedTicks ticks;
    std::uint64_t completed = 0;
    const auto complete = [&](std::uint64_t tick) { return completed >= tick; };
    ticks.Publish(3);
    const std::uint64_t stamped = 5;
    const bool nothing_posted_after = true; // packet n is the last posted: the counters alone look like a lent packet
    {
        R::RenderCap::Played played;
        // The Finish before the replay: tick 5 submitted and completed, then the wait's question.
        completed = 5;
        if (R::RenderCap::MayPublish(false, nothing_posted_after)) {
            ticks.Publish(6);
        }
        completed = 6; // the open tick 6 completes before n's commands are recorded (a later submission)
        CHECK_FALSE(ticks.Free(stamped, complete));
        // After the replay the open tick holds n's commands: now it is a cap.
        played.Done();
        CHECK(R::RenderCap::MayPublish(false, nothing_posted_after));
        CHECK_FALSE(R::RenderCap::MayPublish(false, false)); // a packet posted after: not caught up
        CHECK_FALSE(R::RenderCap::MayPublish(true, nothing_posted_after)); // E prepares
    }
    CHECK_FALSE(R::RenderCap::MayPublish(false, true)); // outside any body: nothing concluded
    {
        const R::RenderCap::LentBody lent; // a lent body: E parked after catching R up
        CHECK(R::RenderCap::MayPublish(false, true));
        CHECK_FALSE(R::RenderCap::MayPublish(true, true));
    }
    CHECK_FALSE(R::RenderCap::MayPublish(false, true)); // restored on exit
}

TEST_CASE("render thread startup: before the first post completion is the device's; the first caught-up post arms the cap",
          "[render-thread][capped-startup]") {
    // Startup under render_thread=on: nothing posted, no cap. A retire loop (Wait(oldest) then drain by IsFree) must see
    // a completed tick as free, or it never ends; fences polled by IsFree must signal.
    R::CappedTicks ticks;
    std::uint64_t completed = 0;
    const auto complete = [&](std::uint64_t tick) { return completed >= tick; };
    CHECK_FALSE(ticks.Free(3, complete)); // not completed yet
    completed = 3;
    CHECK(ticks.Free(3, complete)); // unarmed: the device's answer
    // A catch-up entry before the first post (WaitForIdle at startup) must not arm the cap.
    ticks.Advance(4);
    CHECK(ticks.Cap() == 0);
    CHECK(ticks.Free(3, complete));
    // E's first post: caught up, before its stamps, the open tick 5 arms the cap.
    ticks.Arm(5);
    CHECK(ticks.Cap() == 5);
    CHECK_FALSE(ticks.Free(4, complete)); // armed: tick 4 is free once the cap (5) completed
    completed = 5;
    CHECK(ticks.Free(4, complete));
    CHECK_FALSE(ticks.Free(5, complete)); // stamped in the arming tick: waits for a later cap
    ticks.Advance(7); // armed: a catch-up moves it
    CHECK(ticks.Cap() == 7);
}

TEST_CASE("render thread capped ticks: a stamp is answered by the smallest cap above it, not the newest",
          "[render-thread][capped-history]") {
    R::CappedTicks ticks;
    std::uint64_t completed = 0;
    std::uint64_t asked = 0; // the last tick the device was asked about
    const auto complete = [&](std::uint64_t tick) {
        asked = tick;
        return completed >= tick;
    };
    ticks.Arm(10);
    ticks.Publish(20);
    ticks.Publish(30); // the newest cap: open, far from complete
    CHECK(ticks.Free(0, complete)); // never stamped: free, armed or not
    completed = 12;
    // An old stamp (5) is covered by cap 10, which completed: free without waiting for cap 30.
    CHECK(ticks.Free(5, complete));
    CHECK(asked == 10);
    CHECK(ticks.WaitTarget(5) == 10);
    // Cap 10 is now known complete: a stamp below it costs no device question.
    asked = 0;
    CHECK(ticks.Free(7, complete));
    CHECK(asked == 0);
    CHECK(ticks.CompleteMark() == 10);
    // A stamp between two caps (15) waits only for the next one (20).
    CHECK_FALSE(ticks.Free(15, complete));
    CHECK(asked == 20);
    CHECK(ticks.WaitTarget(15) == 20);
    completed = 20;
    CHECK(ticks.Free(15, complete));
    // A stamp at or above the newest cap has no cover yet: the wait must let its thread publish one.
    CHECK(ticks.WaitTarget(30) == 0);
    CHECK_FALSE(ticks.Free(30, complete));
    // Unarmed: the tick itself.
    R::CappedTicks fresh;
    CHECK(fresh.WaitTarget(4) == 4);
}

TEST_CASE("render thread capped ticks: history overflow keeps old stamps answered by a later cap or the mark",
          "[render-thread][capped-history]") {
    R::CappedTicks ticks;
    std::uint64_t completed = 0;
    const auto complete = [&](std::uint64_t tick) { return completed >= tick; };
    // Not a multiple of the history: the ring wrapped mid-way, its oldest entry is not in slot 0.
    const std::uint64_t published = 3 * R::CappedTicks::kHistory + 5;
    for (std::uint64_t c = 1; c <= published; ++c) {
        ticks.Publish(c * 10);
    }
    // Stamp 15: its tight cap (20) fell out of the history; the oldest kept cap above it covers it.
    const std::uint64_t oldest_kept = (published - R::CappedTicks::kHistory + 1) * 10;
    CHECK(ticks.CapAbove(15) == oldest_kept);
    completed = oldest_kept - 1;
    CHECK_FALSE(ticks.Free(15, complete)); // conservative, never early
    completed = oldest_kept;
    CHECK(ticks.Free(15, complete));
    CHECK(ticks.CompleteMark() == oldest_kept);
    // Caps only move forward.
    ticks.Publish(5);
    CHECK(ticks.Cap() == published * 10);
}

TEST_CASE("render thread: the split's front is marked per thread; its catch-up waits for every posted packet",
          "[render-thread][front-catch-up]") {
    bool marked_here = false;
    bool other_thread = true;
    std::thread front{[&] {
        CHECK_FALSE(R::OnFront());
        R::MarkFrontThread();
        marked_here = R::OnFront();
    }};
    front.join();
    std::thread other{[&] { other_thread = R::OnFront(); }};
    other.join();
    CHECK(marked_here);
    CHECK_FALSE(other_thread); // thread-local: guest cores and the fence thread are not the front
    // The front's wait (CatchUpRender under render_thread=on): R plays a posted packet; the front waits until it ends.
    R::Counters counters;
    R::Channel<8> channel{counters, nullptr, 0};
    channel.Start(nullptr, nullptr);
    std::atomic<bool> in_packet{false};
    std::atomic<bool> release{false};
    struct Hold {
        std::atomic<bool>* in_packet;
        std::atomic<bool>* release;
    } hold{&in_packet, &release};
    channel.Post(
        [](void* context) {
            Hold& h = *static_cast<Hold*>(context);
            h.in_packet->store(true);
            while (!h.release->load()) {
                std::this_thread::yield();
            }
        },
        &hold);
    while (!in_packet.load()) {
        std::this_thread::yield();
    }
    std::atomic<bool> front_done{false};
    std::thread front_wait{[&] {
        R::MarkFrontThread();
        CHECK(channel.WaitForAllPosted());
        CHECK(channel.Played() == 1);
        front_done.store(true);
    }};
    // Release R only once the front is inside the wait: a call that starts after R retired the packet returns false
    // ("did not wait"), which is correct and is not what this case checks.
    while (channel.FrontWaiters() == 0) {
        std::this_thread::yield();
    }
    for (int i = 0; i < 1000; ++i) {
        std::this_thread::yield();
    }
    CHECK_FALSE(front_done.load()); // still waiting while R plays
    release.store(true);
    front_wait.join();
    CHECK(front_done.load());
    channel.Drain();
}

TEST_CASE("render thread third-thread alarm: accepts the split front inside a full-drain interval, counts every other case",
          "[render-thread][owner-check][front-drain]") {
    R::Counters counters;
    R::Channel<8> channel{counters, nullptr, 0};
    channel.Start();
    // E runs on its own thread (the split's back), posts one packet and waits idle after R plays it.
    std::atomic<int> step{0};
    std::atomic<bool> posted_second{false};
    std::atomic<bool> in_packet{false};
    std::atomic<bool> release_packet{false};
    struct Hold {
        std::atomic<bool>* in_packet;
        std::atomic<bool>* release;
    } hold{&in_packet, &release_packet};
    std::thread back{[&] {
        channel.AdoptLender();
        auto noop = [] {};
        channel.LendCallable(noop); // packet 1 played; E is idle and R is caught up
        step.store(1);
        while (step.load() != 2) {
            std::this_thread::yield();
        }
        // Post packet 2 that holds R playing, to verify that a stale drain flag does not hide a live R.
        channel.Post(
            [](void* context) {
                Hold& h = *static_cast<Hold*>(context);
                h.in_packet->store(true);
                while (!h.release->load()) {
                    std::this_thread::yield();
                }
            },
            &hold);
        posted_second.store(true);
        while (step.load() != 3) {
            std::this_thread::yield();
        }
        channel.Drain();
    }};
    while (step.load() != 1) {
        std::this_thread::yield();
    }

    bool drained_before{true};
    bool before_drain_alarm{false};
    bool drained_inside{false};
    bool inside_drain_alarm{true};
    bool concurrent_third_alarm{false};
    bool unmarked_enter_drained{true};
    bool unmarked_enter_alarm{false};
    bool while_r_playing_alarm{false};
    std::uint64_t played_after_wait{0};
    bool after_r_caught_up_alarm{true};
    bool drained_after_leave{true};
    bool after_leave_alarm{false};

    std::thread front{[&] {
        R::MarkFrontThread();
        // Outside a full-drain interval (no drain yet, or only a partial wait): front is still accused.
        drained_before = R::OnFrontDrained();
        before_drain_alarm = channel.CheckThirdThread();

        // Inside a full-drain interval (E idle and R caught up): accepted without incrementing owner_third.
        R::EnterFrontDrain();
        drained_inside = R::OnFrontDrained();
        inside_drain_alarm = channel.CheckThirdThread();

        // At the same time, a real third thread (not the front) is still accused, even if it calls EnterFrontDrain.
        std::thread third{[&] {
            concurrent_third_alarm = channel.CheckThirdThread();
            R::EnterFrontDrain();
            unmarked_enter_drained = R::OnFrontDrained();
            unmarked_enter_alarm = channel.CheckThirdThread();
            R::LeaveFrontDrain();
        }};
        third.join();

        // If R is playing a posted packet, even the marked drained front is accused (cannot race R).
        step.store(2);
        while (!in_packet.load() || !posted_second.load()) {
            std::this_thread::yield();
        }
        while_r_playing_alarm = channel.CheckThirdThread();
        release_packet.store(true);
        (void)channel.WaitForAllPosted();
        played_after_wait = channel.Played();
        after_r_caught_up_alarm = channel.CheckThirdThread();

        // Once the front sends new work (LeaveFrontDrain), the protected interval ends and it is accused again.
        R::LeaveFrontDrain();
        drained_after_leave = R::OnFrontDrained();
        after_leave_alarm = channel.CheckThirdThread();
    }};
    front.join();
    step.store(3);
    back.join();

    CHECK_FALSE(drained_before);
    CHECK(before_drain_alarm);
    CHECK(drained_inside);
    CHECK_FALSE(inside_drain_alarm);
    CHECK(concurrent_third_alarm);
    CHECK_FALSE(unmarked_enter_drained);
    CHECK(unmarked_enter_alarm);
    CHECK(while_r_playing_alarm);
    CHECK(played_after_wait == 2);
    CHECK_FALSE(after_r_caught_up_alarm);
    CHECK_FALSE(drained_after_leave);
    CHECK(after_leave_alarm);
    CHECK(counters.owner_third.load() == 5);
}

TEST_CASE("render thread PD2-E5-S1: RouteStagingRequest and SharedGuard::OnStreamOwner", "[render-thread]") {
    // Unshared: every upload <= region_size, non-deferred takes StreamNoLock without lock.
    CHECK(R::RouteStagingRequest(false, false, false, true, 256, 4096) == R::StagingRoute::StreamNoLock);
    CHECK(R::RouteStagingRequest(false, false, false, true, 4096, 4096) == R::StagingRoute::StreamNoLock);
    // Shared: only the stream owner takes StreamNoLock; R / third thread / non-upload / deferred / oversized take CacheLocked.
    CHECK(R::RouteStagingRequest(true, true, false, true, 256, 4096) == R::StagingRoute::StreamNoLock);
    CHECK(R::RouteStagingRequest(true, true, false, true, 4096, 4096) == R::StagingRoute::StreamNoLock);
    CHECK(R::RouteStagingRequest(true, false, false, true, 256, 4096) == R::StagingRoute::CacheLocked);
    CHECK(R::RouteStagingRequest(true, true, true, true, 256, 4096) == R::StagingRoute::CacheLocked);
    CHECK(R::RouteStagingRequest(true, true, false, false, 256, 4096) == R::StagingRoute::CacheLocked);
    CHECK(R::RouteStagingRequest(true, true, false, true, 4097, 4096) == R::StagingRoute::CacheLocked);

    // Unshared guard: OnStreamOwner is true, Lock returns unlocked.
    R::SharedGuard unshared;
    CHECK_FALSE(unshared.Shared());
    CHECK(unshared.OnStreamOwner());
    CHECK_FALSE(unshared.Lock().owns_lock());

    // Share() without predicate is conservative: OnStreamOwner() is false.
    R::SharedGuard conservative;
    conservative.Share();
    CHECK(conservative.Shared());
    CHECK_FALSE(conservative.OnStreamOwner());
    {
        auto lk = conservative.Lock();
        CHECK(lk.owns_lock());
    }

    // Share(predicate, ctx) reflects the predicate only when shared.
    bool is_owner = false;
    R::SharedGuard predicated;
    predicated.Share([](const void* ctx) noexcept { return *static_cast<const bool*>(ctx); }, &is_owner);
    CHECK(predicated.Shared());
    CHECK_FALSE(predicated.OnStreamOwner());
    is_owner = true;
    CHECK(predicated.OnStreamOwner());
}

TEST_CASE("render thread PD2-E5-S1: E StreamNoLock + fallback vs R and third thread in CacheLocked",
          "[render-thread]") {
    R::Counters counters;
    R::Channel<> channel{counters};
    R::SharedGuard guard;
    guard.Share(
        [](const void* ch) noexcept { return static_cast<const R::Channel<>*>(ch)->OnLender(); },
        &channel);

    // Disjoint state: plain non-atomic stream state (only E touches it) vs mutex-protected cache state.
    std::uint64_t stream_iterator = 0;
    std::uint64_t stream_sum = 0;
    std::uint64_t cache_ops = 0;
    std::uint64_t cache_sum = 0;
    std::atomic<bool> stop{false};

    std::uint64_t e_stream_count = 0;
    std::uint64_t e_fallback_count = 0;
    bool r_saw_stream = false;
    bool third_saw_stream = false;

    struct RContext {
        R::SharedGuard* guard;
        std::uint64_t* cache_ops;
        std::uint64_t* cache_sum;
        bool* r_saw_stream;
    };
    RContext r_ctx{&guard, &cache_ops, &cache_sum, &r_saw_stream};

    channel.Start();

    std::thread third{[&] {
        while (!stop.load(std::memory_order_acquire)) {
            if (R::RouteStagingRequest(guard.Shared(), guard.OnStreamOwner(), false, true, 64, 4096) ==
                R::StagingRoute::StreamNoLock) {
                third_saw_stream = true;
            }
            const auto lk = guard.Lock();
            ++cache_ops;
            cache_sum += 2;
        }
    }};

    std::thread e_thread{[&] {
        channel.AdoptLender();
        for (int i = 0; i < 4000; ++i) {
            if ((i % 32) == 0) {
                channel.Post(
                    [](void* raw) {
                        auto* ctx = static_cast<RContext*>(raw);
                        for (int k = 0; k < 16; ++k) {
                            if (R::RouteStagingRequest(ctx->guard->Shared(), ctx->guard->OnStreamOwner(), false, true,
                                                       64, 4096) == R::StagingRoute::StreamNoLock) {
                                *ctx->r_saw_stream = true;
                            }
                            const auto lk = ctx->guard->Lock();
                            ++(*ctx->cache_ops);
                            *ctx->cache_sum += 1;
                        }
                    },
                    &r_ctx);
            }
            const auto route = R::RouteStagingRequest(guard.Shared(), guard.OnStreamOwner(), false, true, 64, 4096);
            if (route == R::StagingRoute::StreamNoLock && (i % 16) != 0) {
                // Lock-free stream path: plain writes without guard.Lock().
                stream_iterator = (stream_iterator + 64) & 4095;
                stream_sum += stream_iterator;
                ++e_stream_count;
            } else {
                // Periodic TryGetStreamBuffer fallback: takes guard.Lock().
                const auto lk = guard.Lock();
                ++cache_ops;
                cache_sum += 3;
                ++e_fallback_count;
            }
        }
        (void)channel.WaitForAllPosted();
    }};

    e_thread.join();
    stop.store(true, std::memory_order_release);
    third.join();
    channel.Stop();

    CHECK_FALSE(r_saw_stream);
    CHECK_FALSE(third_saw_stream);
    CHECK(e_stream_count == 3750);
    CHECK(e_fallback_count == 250);
    CHECK(cache_ops >= 2250);
    CHECK(cache_sum > 0);
    CHECK(stream_sum > 0);
}


// PD2-E5-D1 (docs/draw-path-plan.md 32.20 item 5): the time E sleeps in a park, by the statistics clock.
namespace {
// Nanoseconds: a park held 80 ms must report most of it as sleep.
std::uint64_t FakeClock() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
} // namespace

TEST_CASE("render thread: E's sleep ticks are counted with the statistics clock and returned to the caller",
          "[render-thread]") {
    for (const bool with_clock : {true, false}) {
        INFO("with clock " << with_clock);
        R::Counters counters;
        std::atomic<int> gate{0};
        const auto blocked = [](void* p) {
            auto* g = static_cast<std::atomic<int>*>(p);
            while (g->load(std::memory_order_acquire) == 0) {
                std::this_thread::yield();
            }
        };
        R::Channel<4> channel{counters, with_clock ? &FakeClock : nullptr, 4};
        channel.Start();
        channel.Post(blocked, &gate);
        std::thread releaser([&gate] {
            std::this_thread::sleep_for(std::chrono::milliseconds(80));
            gate.store(1, std::memory_order_release);
        });
        const std::uint64_t slept = channel.WaitPlayedSlept(channel.Posted());
        releaser.join();
        CHECK(channel.CaughtUp());
        const R::Counters::Snapshot s = counters.Take();
        if (with_clock) {
            CHECK(slept >= 40'000'000); // most of the 80 ms the packet held R was asleep, not spun
            CHECK(slept <= 5'000'000'000ULL);
            CHECK(s.e_sleep_ticks == slept);
            CHECK(s.e_slept >= 1);
        } else {
            CHECK(slept == 0);
            CHECK(s.e_sleep_ticks == 0);
        }
        CHECK(s.catch_up_waits == 1);
        // Already played: no wait, no ticks, not counted again.
        CHECK(channel.WaitPlayedSlept(channel.Posted()) == 0);
        CHECK(counters.Take().catch_up_waits == 0);
        // DC3-F1: WaitPlayedTimed says whether E waited, which the ticks cannot (0 without the clock either way).
        const auto none = channel.WaitPlayedTimed(channel.Posted());
        CHECK_FALSE(none.waited);
        CHECK(none.slept == 0);
        CHECK(counters.Take().catch_up_waits == 0);
        gate.store(0, std::memory_order_release);
        channel.Post(blocked, &gate);
        std::thread second([&gate] {
            std::this_thread::sleep_for(std::chrono::milliseconds(80));
            gate.store(1, std::memory_order_release);
        });
        const auto waited = channel.WaitPlayedTimed(channel.Posted());
        second.join();
        CHECK(waited.waited);
        CHECK((waited.slept != 0) == with_clock);
        CHECK(counters.Take().catch_up_waits == 1);
        channel.Drain();
    }
    R::Counters counters;
    counters.e_sleep_ticks.store(8000);
    CHECK(R::FormatLine(counters.Take(), 64, 1.0, 2.0).find("E slept 0/s (4.0 ms/s)") != std::string::npos);
    CHECK(counters.Take().e_sleep_ticks == 0); // a window count: taken
}

TEST_CASE("render thread N1: the list cut's wait for R by mode, guest write mark and played packet (truth table)",
          "[render-thread][n1]") {
    // docs/critical-path-study.md 10.129 N1, policy list_cut_render_wait.
    using W = R::CutRenderWait;
    struct Row {
        W mode;
        std::uint64_t mark;
        std::uint64_t played;
        std::uint64_t until;
        bool everything;
        bool compare;
    };
    const Row rows[] = {
        // all: the wait before N1, whatever the mark says.
        {W::All, 0, 0, 0, true, false},
        {W::All, 9, 3, 0, true, false},
        {W::All, 3, 9, 0, true, false},
        // mark: no write to guest memory posted yet, or its packet already played: nothing.
        {W::Mark, 0, 0, 0, false, false},
        {W::Mark, 0, 7, 0, false, false},
        {W::Mark, 5, 5, 0, false, false},
        {W::Mark, 5, 6, 0, false, false},
        // R behind the mark: up to the mark only, not past it.
        {W::Mark, 5, 4, 5, false, false},
        {W::Mark, 5, 0, 5, false, false},
        {W::Mark, 1, 0, 1, false, false},
        // verify: the mark's wait, and the full wait still owed with the entry compared around it.
        {W::Verify, 0, 0, 0, false, true},
        {W::Verify, 5, 5, 0, false, true},
        {W::Verify, 5, 4, 5, false, true},
    };
    for (const Row& row : rows) {
        INFO("mode " << R::CutRenderWaitName(row.mode) << " mark " << row.mark << " played " << row.played);
        const R::CutRenderPlan plan = R::PlanCutRenderWait(row.mode, row.mark, row.played);
        CHECK(plan.until == row.until);
        CHECK(plan.everything == row.everything);
        CHECK(plan.compare == row.compare);
    }
    // The values are the policy's (core/policy_registry.h ListCutRenderWait), in the order of its modes.
    CHECK(static_cast<int>(W::All) == 0);
    CHECK(static_cast<int>(W::Mark) == 1);
    CHECK(static_cast<int>(W::Verify) == 2);
    CHECK(std::string{R::CutRenderWaitName(W::All)} == "all");
    CHECK(std::string{R::CutRenderWaitName(W::Mark)} == "mark");
    CHECK(std::string{R::CutRenderWaitName(W::Verify)} == "verify");
}

namespace {
// N1 helpers: a packet that holds R until its gate opens, and a front call with a deadline (a wait that never ends is
// reported as a failed check, then released by posting what it waits for).
void HoldUntilOpen(void* gate) {
    auto* const open = static_cast<std::atomic<bool>*>(gate);
    while (!open->load(std::memory_order_acquire)) {
        std::this_thread::yield();
    }
}
void NoOp(void*) {}
template <class F>
bool FinishesWithin(std::thread& worker, const std::atomic<bool>& done, F&& release) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!done.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const bool finished = done.load(std::memory_order_acquire);
    if (!finished) {
        release();
    }
    worker.join();
    return finished;
}
const auto no_pause = [](std::uint32_t) { std::this_thread::yield(); };
} // namespace

TEST_CASE("render thread N1: the guest write mark only grows; a cut waits for R up to it, not past it",
          "[render-thread][n1]") {
    R::Counters counters;
    std::atomic<bool> first_open{false};
    std::atomic<bool> second_open{false};
    std::atomic<bool> pending{false};
    R::Channel<8> channel{counters, nullptr, 32};
    CHECK(channel.GuestWriteMark() == 0);
    channel.Start();
    channel.Post(&HoldUntilOpen, &first_open);
    channel.Post(&HoldUntilOpen, &second_open);
    channel.PublishGuestWriteMark(1); // packet 1 writes guest memory; packet 2 does not
    channel.PublishGuestWriteMark(0); // only grows: E's later, lower number does not move it back
    CHECK(channel.GuestWriteMark() == 1);

    R::CutRequest request{R::CutRenderWait::Mark};
    std::atomic<bool> done{false};
    bool everything = false;
    std::thread front([&] {
        (void)R::WaitAtCut(channel, pending, request, [&] { everything = true; return true; }, no_pause);
        done.store(true, std::memory_order_release);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK_FALSE(done.load(std::memory_order_acquire)); // R has not played the mark's packet
    first_open.store(true, std::memory_order_release);
    CHECK(FinishesWithin(front, done, [&] { second_open.store(true, std::memory_order_release); }));
    CHECK_FALSE(everything);
    CHECK(channel.Played() == 1); // packet 2 still holds R: the cut did not wait for it
    CHECK(request.behind);
    second_open.store(true, std::memory_order_release);
    channel.Drain();

    // R past the mark: nothing to wait for, and nothing behind once R played everything.
    R::CutRequest caught_up{R::CutRenderWait::Verify};
    CHECK_FALSE(R::WaitAtCut(channel, pending, caught_up, [] { return true; }, no_pause));
    CHECK_FALSE(caught_up.behind);
    // A pending carried operation counts as behind (R still has it to play).
    pending.store(true, std::memory_order_relaxed);
    R::CutRequest carried{R::CutRenderWait::Mark};
    (void)R::WaitAtCut(channel, pending, carried, [] { return true; }, no_pause);
    CHECK(carried.behind);
    // All: the hook's wait before N1, whatever the mark.
    R::CutRequest all{R::CutRenderWait::All, true};
    bool all_everything = false;
    CHECK(R::WaitAtCut(channel, pending, all, [&] { all_everything = true; return true; }, no_pause));
    CHECK(all_everything);
    CHECK_FALSE(all.behind);
}

TEST_CASE("render thread N1: a mark still in E's carried operations is asked for, then waited for once posted",
          "[render-thread][n1]") {
    R::front_asks_carried.store(false, std::memory_order_release);
    R::Counters counters;
    std::atomic<bool> pending{true};
    std::atomic<bool> played_op{false};
    R::Channel<8> channel{counters, nullptr, 32};
    channel.Start();
    channel.AdoptLender();
    // The report travels in Posted() + 1, not posted yet: E holds it in its carried operations.
    channel.PublishGuestWriteMark(channel.Posted() + 1);
    std::atomic<bool> asked{false};
    std::atomic<bool> e_stop{false};
    std::thread e([&] {
        // E lets its carried operations go when the front asks (or after a while, so that a front that never asks still
        // ends): it posts them, then clears its flag.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        while (!R::front_asks_carried.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline &&
               !e_stop.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
        asked.store(R::front_asks_carried.load(std::memory_order_acquire), std::memory_order_relaxed);
        channel.AdoptLender();
        channel.Post([](void* p) { static_cast<std::atomic<bool>*>(p)->store(true, std::memory_order_release); },
                     &played_op);
        pending.store(false, std::memory_order_release);
    });
    R::CutRequest request{R::CutRenderWait::Mark};
    std::atomic<bool> done{false};
    std::thread front([&] {
        (void)R::WaitAtCut(channel, pending, request, [] { return true; }, no_pause);
        done.store(true, std::memory_order_release);
    });
    CHECK(FinishesWithin(front, done, [&] { e_stop.store(true, std::memory_order_release); }));
    e.join();
    CHECK(asked.load());
    CHECK(played_op.load(std::memory_order_acquire)); // the report's packet was played before the cut went on
    CHECK_FALSE(R::front_asks_carried.load(std::memory_order_acquire)); // the request is withdrawn
    channel.Drain();
}

TEST_CASE("render thread N1: a mark whose carried operation E ran itself ends the wait at what is posted",
          "[render-thread][n1]") {
    R::front_asks_carried.store(false, std::memory_order_release);
    R::Counters counters;
    std::atomic<bool> pending{true};
    R::Channel<8> channel{counters, nullptr, 32};
    channel.Start();
    channel.AdoptLender();
    channel.Post(&NoOp, nullptr);
    channel.Drain();
    channel.PublishGuestWriteMark(channel.Posted() + 1); // 2, never posted below
    std::thread e([&] {
        // As in the case above: a front that never asks still ends (that case checks the request).
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        while (!R::front_asks_carried.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::yield();
        }
        // R idle: E runs its carried operations itself (DrainCarriedOnEngine) and posts nothing.
        pending.store(false, std::memory_order_release);
    });
    R::CutRequest request{R::CutRenderWait::Mark};
    std::atomic<bool> done{false};
    std::thread front([&] {
        (void)R::WaitAtCut(channel, pending, request, [] { return true; }, no_pause);
        done.store(true, std::memory_order_release);
    });
    CHECK(FinishesWithin(front, done, [&] {
        channel.Post(&NoOp, nullptr); // packet 2: what a wait past the posted packets would be waiting for
    }));
    e.join();
    CHECK(channel.Played() == 1);
    CHECK_FALSE(request.behind);
    channel.Drain();
}

TEST_CASE("render thread N1: the cut's request reaches the front_drain hook only during the call", "[render-thread][n1]") {
    struct Seen {
        R::CutRequest* request{};
        unsigned calls{};
    } seen;
    auto& hook = VideoCommon::SessionLifecycle::Current().Hooks().front_drain;
    hook.context.store(&seen, std::memory_order_relaxed);
    hook.function.store(
        [](void* context) {
            auto& s = *static_cast<Seen*>(context);
            s.request = R::cut_request;
            ++s.calls;
            if (s.request != nullptr) {
                s.request->behind = true;
            }
            return true;
        },
        std::memory_order_release);
    R::CutRequest request{R::CutRenderWait::Mark};
    CHECK(R::WaitForRenderAtCut(request));
    CHECK(seen.calls == 1);
    CHECK(seen.request == &request);
    CHECK(request.behind);
    CHECK(R::cut_request == nullptr);
    // A drain (not a cut) sends no request: the hook waits for everything.
    CHECK(R::WaitForRenderAtDrain());
    CHECK(seen.calls == 2);
    CHECK(seen.request == nullptr);
    hook.function.store(nullptr, std::memory_order_release);
    // No hook (no render thread): nothing waited for, the request untouched.
    R::CutRequest alone{R::CutRenderWait::Mark};
    CHECK_FALSE(R::WaitForRenderAtCut(alone));
    CHECK_FALSE(alone.behind);
    CHECK(R::cut_request == nullptr);
}

TEST_CASE("render thread N1: the list cut part of the line, by mode; the counters are a window's", "[render-thread][n1]") {
    R::CutWaitCounters counters;
    counters.cuts.store(40);
    counters.behind.store(20);
    counters.compared.store(12);
    counters.uncovered.store(6);
    counters.disagree.store(2);
    const R::CutWaitCounters::Snapshot s = counters.Take();
    CHECK(s.cuts == 40);
    CHECK(s.behind == 20);
    CHECK(s.compared == 12);
    CHECK(s.uncovered == 6);
    CHECK(s.disagree == 2);
    const R::CutWaitCounters::Snapshot empty = counters.Take();
    CHECK(empty.cuts + empty.behind + empty.compared + empty.uncovered + empty.disagree == 0);
    // all: nothing is counted and nothing printed.
    CHECK(R::FormatCutWait(s, R::CutRenderWait::All, 2.0).empty());
    CHECK(R::FormatCutWait(s, R::CutRenderWait::Mark, 2.0) ==
          "; list_cut_render_wait=mark: cuts 20/s, ended with R still behind 10/s");
    CHECK(R::FormatCutWait(s, R::CutRenderWait::Verify, 2.0) ==
          "; list_cut_render_wait=verify: cuts 20/s, ended with R still behind 10/s; verify: compared 6/s, not compared "
          "(no coverage) 3/s, disagree 1/s (must be 0)");
}

TEST_CASE("render thread N2: a list cut's target by mode, previous target, write position and last writer (truth table)",
          "[render-thread][n2]") {
    // docs/critical-path-study.md 10.129 N2, policy list_cut_target.
    using T = R::CutTarget;
    struct Row {
        T mode;
        std::uint64_t previous;
        std::uint64_t write_position;
        std::uint64_t last_writer;
        std::uint64_t target;
    };
    const Row rows[] = {
        // sync: everything sent, whatever the last writer (the wait before N2).
        {T::Sync, 0, 10, 4, 10},
        {T::Sync, 0, 10, 10, 10},
        {T::Sync, 0, 10, 0, 10},
        {T::Sync, 8, 10, 4, 10},
        // writer: up to the last writer only.
        {T::Writer, 0, 10, 4, 4},
        {T::Writer, 0, 10, 10, 10},
        {T::Writer, 0, 10, 0, 0},
        {T::Writer, 3, 10, 4, 4},
        // a queued release raised the target past the last writer: kept, never lowered.
        {T::Writer, 8, 10, 4, 8},
        {T::Writer, 10, 10, 4, 10},
        // a last writer past what was sent cannot be waited for (the front never notes one): write_position.
        {T::Writer, 0, 10, 12, 10},
        // verify: its effect is sync's.
        {T::Verify, 0, 10, 4, 10},
        {T::Verify, 8, 10, 0, 10},
    };
    for (const Row& row : rows) {
        INFO("mode " << R::CutTargetName(row.mode) << " previous " << row.previous << " write " << row.write_position
                     << " writer " << row.last_writer);
        CHECK(R::PlanCutTarget(row.mode, row.previous, row.write_position, row.last_writer) == row.target);
    }
    // The values are the policy's (core/policy_registry.h ListCutTarget), in the order of its modes.
    CHECK(static_cast<int>(T::Sync) == 0);
    CHECK(static_cast<int>(T::Writer) == 1);
    CHECK(static_cast<int>(T::Verify) == 2);
    CHECK(std::string{R::CutTargetName(T::Sync)} == "sync");
    CHECK(std::string{R::CutTargetName(T::Writer)} == "writer");
    CHECK(std::string{R::CutTargetName(T::Verify)} == "verify");
}

TEST_CASE("render thread N2: which ring entries may write guest memory through the GPU (truth table)",
          "[render-thread][n2]") {
    using E = R::CutRingEntry;
    struct Row {
        E kind;
        bool other_engine;
        bool executable;
        bool writer;
    };
    const Row rows[] = {
        // Another engine (copy, 2D, compute, an unknown one): every entry, executable or not.
        {E::Method, true, false, true},
        {E::Method, true, true, true},
        {E::MacroWrite, true, false, true},
        {E::Multi, true, false, true},
        // The 3D engine: a method the back sinks is a pure register write; an executable one is not.
        {E::Method, false, false, false},
        {E::Method, false, true, true},
        // A 3D macro write or run reaches ProcessDirtyRegisters at once (a deferred instanced draw): a writer.
        {E::MacroWrite, false, false, true},
        {E::MacroWrite, false, true, true},
        {E::Multi, false, false, true},
        {E::Multi, false, true, true},
        // A deferred call is not classified: a writer on any engine. A macro's end writes no memory.
        {E::Call, false, false, true},
        {E::Call, true, false, true},
        {E::MacroEnd, false, false, false},
        {E::MacroEnd, true, true, false},
    };
    for (const Row& row : rows) {
        INFO("kind " << static_cast<int>(row.kind) << " other " << row.other_engine << " executable " << row.executable);
        CHECK(R::CutWriterEntry(row.kind, row.other_engine, row.executable) == row.writer);
    }
}

TEST_CASE("render thread N2: the list cut target line, by mode; the counters are a window's", "[render-thread][n2]") {
    R::CutTargetCounters counters;
    counters.cuts.store(40);
    counters.shortened.store(30);
    counters.compared.store(12);
    counters.uncovered.store(6);
    counters.disagree.store(2);
    const R::CutTargetCounters::Snapshot s = counters.Take();
    CHECK(s.cuts == 40);
    CHECK(s.shortened == 30);
    CHECK(s.compared == 12);
    CHECK(s.uncovered == 6);
    CHECK(s.disagree == 2);
    const R::CutTargetCounters::Snapshot empty = counters.Take();
    CHECK(empty.cuts + empty.shortened + empty.compared + empty.uncovered + empty.disagree == 0);
    // sync: nothing is counted and nothing printed.
    CHECK(R::FormatCutTarget(s, R::CutTarget::Sync, 2.0).empty());
    CHECK(R::FormatCutTarget(s, R::CutTarget::Writer, 2.0) ==
          "List cut target (docs/critical-path-study.md 10.129 N2, list_cut_target=writer): cuts 20/s, the last writer "
          "before the sync position 15/s");
    CHECK(R::FormatCutTarget(s, R::CutTarget::Verify, 2.0) ==
          "List cut target (docs/critical-path-study.md 10.129 N2, list_cut_target=verify): cuts 20/s, the last writer "
          "before the sync position 15/s; verify: compared 6/s, not compared (no coverage) 3/s, disagree 1/s (must be 0)");
}

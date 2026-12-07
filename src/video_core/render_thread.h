// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <utility>

#if defined(_M_X64) || defined(__x86_64__) || defined(_M_IX86) || defined(__i386__)
#include <immintrin.h>
#endif

#include "common/thread.h"
#include "common/thread_budget.h"
#include "video_core/session_lifecycle.h"
#include "video_core/shader_build_stats.h"

// docs/draw-path-plan.md 29 (PD-2 E2, policy render_thread): the render thread R ("GPURender") and the hop that lends it a
// draw. Own port of the "lent" step of xDarkWindx/xFritchx c36d853 (src/video_core/one_follower.{h,cpp}, step 1: R exists
// and every draw is lent); the differences are listed below.
//
// Roles. E is the thread that prepares draws today (the split's back, or the GPU thread without the split). R is a new
// thread that only plays packets. In E2 every packet is LENT: E posts it and parks; R runs the packet's function (the draw's
// own code, on E's engine and caches) and releases E. Exclusion is by hand-off, not by locks: while a lent packet plays, E
// runs nothing; while E runs, R has nothing to play. The same code runs in the same order; only the thread differs.
//
// Pure (standard library only: no Vulkan, no log), so that the tests run THE channel (src/tests/video_core/
// render_thread.cpp, built by tools/frame-stats-harness with ThreadSanitizer among others).
//
// Shape:
//  - Ring: single producer (E), single consumer (R), bounded, packets by value with a number (1, 2, ... in posting order).
//    E2 only lends, so it never holds more than one packet; Post (no park) is there for E4's run-ahead and for the tests.
//  - Channel::Lend: post, wake R if it sleeps, spin, then sleep until R's `played` reaches the packet's number. An exception
//    the function throws on R is kept and rethrown on E, after the park.
//  - R: plays packets in order; between packets it spins for a while, then sleeps on an atomic wait.
//  - Stop: R retires every packet already posted, then exits. A Lend with no running R (before
//    Start, after Stop, or on R itself) runs the function in place, counted.
//  - Owner checks (render_thread=verify; must be 0): CheckOwner in an entry R and E share counts a call from R outside a lent
//    packet ("owner on R"), from the lending thread while R plays one ("owner on E", E is meant to be parked), and from any
//    other thread while R plays one ("third thread").
//  - LentIdentity: the thread-local state of E that the lent code reads or writes (statistics flags, diagnostic owners, the
//    composite owner's token) is copied to R for the packet and back to E after it, so that R counts as E while E is parked.
//
// Memory order. The packet slot is plain data handed over by the ring's release/acquire indices; what the function did is
// handed back by `played` (release on R, acquire on E). Waking is Dekker's: the sleeper stores its flag and then loads the
// condition, the waker stores the condition and then loads the flag, all four sequentially consistent, so one of the two sees
// the other (no lost wake-up; no fence needed, which GCC's ThreadSanitizer does not model).
//
// Differences from the reference: no register view, spans or draw player (E3, E4); one kind of packet (a call) instead of
// lent, op, draw and delta packets; no lock hand-over (E holds no lock when it lends a draw: the callers are the engines'
// draw methods); the waits spin with Relax; counters only with a clock (statistics on).
namespace VideoCommon::RenderThread {

/// The modes of the policy render_thread (core/policy_registry.h; lent and verify are retired with E1-B).
enum class Mode : std::uint8_t {
    Off = 0, ///< no render thread: draws run on E, as before
    On = 1,  ///< E4: plain draws posted (E runs ahead), the rest lent (a declared relaxed mode)
};

[[nodiscard]] constexpr const char* ModeName(Mode mode) {
    switch (mode) {
    case Mode::Off:
        return "off";
    case Mode::On:
        return "on";
    }
    return "?";
}

/// A clock for the statistics (BackStats::Stamp in the emulator). Null: nothing is timed or counted but the alarms.
using Clock = std::uint64_t (*)();

/// One packet: a call R makes. By value: the ring copies it.
struct Packet {
    std::uint64_t number{};      ///< 1, 2, ... in posting order
    void (*function)(void*){};   ///< run on R
    void* argument{};            ///< lives until the packet is played (a lent packet's lives on E's parked stack)
    std::uint64_t posted{};      ///< clock at the post (0 without a clock)
};

/// Single producer, single consumer, bounded. The producer owns `tail`, the consumer `head`.
template <std::size_t Capacity>
class Ring {
    static_assert(Capacity != 0 && (Capacity & (Capacity - 1)) == 0, "a power of two");

public:
    /// Producer: false when full.
    [[nodiscard]] bool TryPush(const Packet& packet) {
        const std::uint64_t at = tail.load(std::memory_order_relaxed);
        if (at - cached_head == Capacity) {
            cached_head = head.load(std::memory_order_acquire);
            if (at - cached_head == Capacity) {
                return false;
            }
        }
        slots[at & (Capacity - 1)] = packet;
        // Sequentially consistent: the store half of the waker's side of Dekker (the producer then loads R's sleep flag).
        tail.store(at + 1, std::memory_order_seq_cst);
        return true;
    }
    /// Producer: release-only push for Channel::Push, which immediately publishes `posted_published` with seq_cst
    /// (paired with R's WaitForPacket checking `posted_published` with seq_cst). Saves one XCHG per packet.
    [[nodiscard]] bool TryPushRelease(const Packet& packet) {
        const std::uint64_t at = tail.load(std::memory_order_relaxed);
        if (at - cached_head == Capacity) {
            cached_head = head.load(std::memory_order_acquire);
            if (at - cached_head == Capacity) {
                return false;
            }
        }
        slots[at & (Capacity - 1)] = packet;
        tail.store(at + 1, std::memory_order_release);
        return true;
    }
    /// Consumer: false when empty.
    [[nodiscard]] bool TryPop(Packet& out) {
        const std::uint64_t at = head.load(std::memory_order_relaxed);
        if (at == cached_tail) {
            cached_tail = tail.load(std::memory_order_acquire);
            if (at == cached_tail) {
                return false;
            }
        }
        out = slots[at & (Capacity - 1)];
        head.store(at + 1, std::memory_order_release);
        return true;
    }
    /// Producer: packets in the ring (the consumer may be taking one).
    [[nodiscard]] std::uint64_t Size() const {
        return tail.load(std::memory_order_relaxed) - head.load(std::memory_order_acquire);
    }
    /// Producer: conservative upper bound without touching R's `head` cache line; refreshes `cached_head` only when
    /// the upper bound exceeds `threshold`.
    [[nodiscard]] std::uint64_t SizeIfAbove(std::uint64_t threshold) {
        const std::uint64_t cur_tail = tail.load(std::memory_order_relaxed);
        if (cur_tail - cached_head <= threshold) [[likely]] {
            return 0;
        }
        cached_head = head.load(std::memory_order_acquire);
        return cur_tail - cached_head;
    }
    /// Consumer: whether the producer published a packet not taken yet (sequentially consistent: R's sleep check).
    [[nodiscard]] bool HasPacket() const {
        return head.load(std::memory_order_relaxed) != tail.load(std::memory_order_seq_cst);
    }
    [[nodiscard]] std::uint64_t HeadRelaxed() const noexcept {
        return head.load(std::memory_order_relaxed);
    }
    [[nodiscard]] const std::atomic<std::uint64_t>& TailAtomic() const noexcept {
        return tail;
    }
    static constexpr std::size_t capacity = Capacity;

private:
    std::array<Packet, Capacity> slots{};
    alignas(64) std::atomic<std::uint64_t> head{0};
    std::uint64_t cached_tail{0}; ///< consumer-private shadow of tail
    alignas(64) std::atomic<std::uint64_t> tail{0};
    std::uint64_t cached_head{0}; ///< producer-private shadow of head
};

/// The counters of the "Render thread" line. Relaxed atomics: E and R both write them (E2 serializes them anyway).
struct Counters {
    std::atomic<std::uint8_t> mode{0};              ///< Mode while a channel runs (the line prints while not Off)
    /// docs/back-thread-split-plan.md 3.38: whether the channel stamps each packet (hop_in, play, hop_out, r_busy,
    /// r_idle); without, the line says n/a for them. Set by the channel; the counts do not depend on it.
    std::atomic<bool> packets_timed{true};
    std::atomic<std::uint64_t> lent{};              ///< packets lent (E parked for each)
    std::atomic<std::uint64_t> posted{};            ///< packets posted without a park
    std::atomic<std::uint64_t> in_place{};          ///< lends run in place: no R running (or on R itself)
    std::atomic<std::uint64_t> hop_in{};            ///< ticks from the post to R starting the packet (lent)
    std::atomic<std::uint64_t> hop_out{};           ///< ticks from R ending the packet to E resuming (lent)
    std::atomic<std::uint64_t> play{};              ///< ticks R ran lent packets
    std::atomic<std::uint64_t> r_busy{};            ///< ticks R ran any packet
    std::atomic<std::uint64_t> r_idle{};            ///< ticks R waited for packets
    std::atomic<std::uint64_t> r_slept{};           ///< R's waits that ended in a sleep
    std::atomic<std::uint64_t> e_slept{};           ///< E's parks that ended in a sleep
    std::atomic<std::uint64_t> e_sleep_ticks{};     ///< PD2-E5-D1: ticks E spent inside the sleep (stats clock only)
    std::atomic<std::uint64_t> high_water{};        ///< most packets in the ring at a post, this window
    std::atomic<std::uint64_t> ring_full{};         ///< posts that waited for R to take a packet (the ring was full)
    std::atomic<std::uint64_t> catch_up_waits{};    ///< WaitPlayed calls that found R behind (E waited for R)
    std::atomic<std::uint64_t> errors{};            ///< exceptions thrown on R and rethrown on E
    std::atomic<std::uint64_t> errors_dropped{};    ///< exceptions of posted packets past the first kept (logged by E)
    // Owner checks (render_thread=verify), process totals: never taken, the alarm.
    std::atomic<std::uint64_t> owner_on_e{};
    std::atomic<std::uint64_t> owner_on_r{};
    std::atomic<std::uint64_t> owner_third{};
    std::atomic<std::uint64_t> draws_off_render{};  ///< a draw body entered off R while lending is on

    struct Snapshot {
        Mode mode{Mode::Off};
        bool packets_timed{true};
        std::uint64_t lent{}, posted{}, in_place{}, hop_in{}, hop_out{}, play{}, r_busy{}, r_idle{}, r_slept{}, e_slept{}, e_sleep_ticks{},
            high_water{}, ring_full{}, catch_up_waits{}, errors{}, errors_dropped{};
        std::uint64_t owner_on_e{}, owner_on_r{}, owner_third{}, draws_off_render{};
        [[nodiscard]] std::uint64_t OwnerProblems() const {
            return owner_on_e + owner_on_r + owner_third + draws_off_render;
        }
    };
    /// The window's values, resetting the window counters (the owner checks are process totals).
    [[nodiscard]] Snapshot Take() {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Snapshot s;
        s.mode = static_cast<Mode>(mode.load(std::memory_order_relaxed));
        s.packets_timed = packets_timed.load(std::memory_order_relaxed);
        s.lent = take(lent);
        s.posted = take(posted);
        s.in_place = take(in_place);
        s.hop_in = take(hop_in);
        s.hop_out = take(hop_out);
        s.play = take(play);
        s.r_busy = take(r_busy);
        s.r_idle = take(r_idle);
        s.r_slept = take(r_slept);
        s.e_slept = take(e_slept);
        s.e_sleep_ticks = take(e_sleep_ticks);
        s.high_water = take(high_water);
        s.ring_full = take(ring_full);
        s.catch_up_waits = take(catch_up_waits);
        s.errors = take(errors);
        s.errors_dropped = take(errors_dropped);
        s.owner_on_e = owner_on_e.load(std::memory_order_relaxed);
        s.owner_on_r = owner_on_r.load(std::memory_order_relaxed);
        s.owner_third = owner_third.load(std::memory_order_relaxed);
        s.draws_off_render = draws_off_render.load(std::memory_order_relaxed);
        return s;
    }
};
/// The emulator's counters (one rasterizer). The tests give their channels their own.
inline Counters stats;

namespace Detail {
/// Pauses the core while a side spins for the other (a yield where the host has no pause instruction).
inline void Relax() {
#if defined(_M_X64) || defined(__x86_64__) || defined(_M_IX86) || defined(__i386__)
    _mm_pause();
#else
    std::this_thread::yield();
#endif
}
inline void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) {
    counter.fetch_add(value, std::memory_order_relaxed);
}
/// The channel whose R this thread is; null on every other thread.
inline thread_local const void* render_of{nullptr};
/// A process-unique, non-zero token for the calling thread, never reused (a thread address or id may be after the thread
/// ends). E's identity is the channel's copy of it (Channel::AdoptLender): one E at a time, whichever thread took it last.
/// Not carried to R by a lent packet (LentIdentity): R stays R.
[[nodiscard]] inline std::uint64_t ThreadToken() noexcept {
    static std::atomic<std::uint64_t> next{1};
    thread_local const std::uint64_t token = next.fetch_add(1, std::memory_order_relaxed);
    return token;
}
} // namespace Detail

/// Pauses before a waiting side sleeps (about the split's 8192 between the front and the back).
inline constexpr std::uint32_t DefaultSpins = 8192;
/// The emulator's ring: E2 holds at most one packet; E4's run-ahead window will be bounded by it.
inline constexpr std::size_t RingCapacity = 256;

/// BC1-B5: a failed carry leaves no valid continuation of the accepted stream.
inline std::atomic<bool> fatal_halt{false};

inline void PublishFatalHalt() noexcept {
    fatal_halt.store(true, std::memory_order_release);
}

inline void ThrowIfFatalHalt() {
    if (fatal_halt.load(std::memory_order_acquire)) [[unlikely]] {
        throw std::runtime_error("Render thread: fatal halt published");
    }
}

template <class Operation>
decltype(auto) PublishHaltOnFailure(Operation&& operation) {
    try {
        return operation();
    } catch (...) {
        PublishFatalHalt();
        throw;
    }
}

[[nodiscard]] inline bool OnFrontDrained() noexcept;

template <std::size_t Capacity = RingCapacity>
class Channel {
public:
    /// `counters`: where the statistics and alarms go. `clock`: see Clock. `spins`: pauses before E or R sleeps.
    /// `timed_packets_` (docs/back-thread-split-plan.md 3.38): with a clock, also stamp each packet (the R busy and idle
    /// time and the hops of a lent draw, the medium level of the statistics); off, the clock times E's sleeps only.
    explicit Channel(Counters& counters_, Clock clock_ = nullptr, std::uint32_t spins_ = DefaultSpins,
                     bool timed_packets_ = true)
        : counters{counters_}, clock{clock_}, spins{spins_}, timed_packets{clock_ != nullptr && timed_packets_} {
        counters.packets_timed.store(timed_packets, std::memory_order_relaxed);
    }
    ~Channel() {
        Stop();
    }
    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;

    /// Owner: creates R. `on_start(context)` runs first on R (its name, priority, host-thread registration).
    void Start(void (*on_start)(void*) = nullptr, void* context = nullptr) {
        if (thread.joinable()) {
            return;
        }
        stopping.store(false, std::memory_order_seq_cst);
        thread = std::thread([this, on_start, context] {
            Detail::render_of = this;
            if (on_start != nullptr) {
                on_start(context);
            }
            Loop();
            Detail::render_of = nullptr;
        });
        running.store(true, std::memory_order_release);
    }

    /// Owner: R retires every packet already posted, then exits. Idempotent. A kept exception of a posted packet is dropped
    /// (counted: nobody is left to rethrow it).
    void Stop() {
        if (!thread.joinable()) {
            return;
        }
        running.store(false, std::memory_order_seq_cst);
        stopping.store(true, std::memory_order_seq_cst);
        WakeRender();
        thread.join();
        if (std::exchange(kept_error, nullptr) != nullptr) {
            Detail::Add(counters.errors_dropped, 1);
        }
    }

    /// Whether R runs (Start made it and Stop did not end it).
    [[nodiscard]] bool Running() const {
        return running.load(std::memory_order_acquire);
    }
    /// Whether the calling thread is this channel's E (the last AdoptLender, lend or post).
    [[nodiscard]] bool OnLender() const {
        return lender.load(std::memory_order_acquire) == Detail::ThreadToken();
    }
    /// The thread that runs the methods from now on: E, and the thread that was E before no longer is. Called where that
    /// thread changes (the split's back starting, the front taking the methods back: TakeDrawThread) and at the channel
    /// bind, before any lend or post. Without it E's entries before its first draw (a Clear) skip the catch-up that syncs
    /// the render thread's view engine, and the owner checks take the old thread for E and the new one for a third.
    /// The caller orders the hand-over (a thread start or a join): E's plain fields pass with it.
    void AdoptLender() {
        lender.store(Detail::ThreadToken(), std::memory_order_release);
    }
    /// Whether the calling thread is this channel's R.
    [[nodiscard]] bool OnRender() const {
        return Detail::render_of == this;
    }
    /// The last packet number posted (E) and played (any thread).
    [[nodiscard]] std::uint64_t Posted() const {
        return next_number;
    }
    [[nodiscard]] std::uint64_t Played() const {
        return played.load(std::memory_order_acquire);
    }
    /// The packet R plays now (0 between packets).
    [[nodiscard]] std::uint64_t PlayingNumber() const {
        return playing.load(std::memory_order_relaxed);
    }
    /// The last packet number posted, for any thread (E publishes it at each post, release).
    [[nodiscard]] std::uint64_t PostedPublished() const {
        return posted_published.load(std::memory_order_acquire);
    }
    /// The counter PostedPublished reads, for a reader that keeps a pointer to it (the page ledger's retire position,
    /// docs/critical-path-study.md 10.151): the channel's owner hands it out and takes it back before the channel goes.
    [[nodiscard]] const std::atomic<std::uint64_t>& PostedPublishedCounter() const noexcept {
        return posted_published;
    }
    /// Any thread but R (the split's front at a drain, E4e): waits until R retired every packet posted before the call.
    /// Returns whether it waited. A no-op without a running R.
    bool WaitForAllPosted() {
        return WaitForPlayed(PostedPublished());
    }
    /// docs/critical-path-study.md 10.129 N1 (E): `number` is a packet that carries a write R makes to guest memory
    /// without a loan (a report, a posted wait for idle's sync). The mark only grows: E is its only writer. Release:
    /// the split's front reads it after the back's `consumed` reached a cut (GuestWriteMark), and E published it before
    /// it handed that position back, so the front sees every mark of the entries before the cut.
    void PublishGuestWriteMark(std::uint64_t number) {
        if (number > guest_write_mark.load(std::memory_order_relaxed)) {
            guest_write_mark.store(number, std::memory_order_release);
        }
    }
    /// Any thread: the last guest write mark E published (0: none since the channel was made).
    [[nodiscard]] std::uint64_t GuestWriteMark() const {
        return guest_write_mark.load(std::memory_order_acquire);
    }
    /// Any thread but R: WaitForAllPosted up to packet `target` only (N1: the guest write mark). The caller makes sure
    /// `target` is posted (a packet E never posts would keep it waiting). Returns whether it waited.
    bool WaitForPlayed(std::uint64_t target) {
        if (!Running() || OnRender() || played.load(std::memory_order_acquire) >= target) {
            return false;
        }
        // Counted only on the path that really waits (the early return above is the common "already played" one), so a
        // test can tell the call is past its check before it lets R retire the packet.
        front_waiters.fetch_add(1, std::memory_order_seq_cst);
        // The overlay's thread rows (common/thread_budget.h): the spin is stamped at its edges only.
        std::uint64_t spin = Common::ThreadBudget::SpinBegin();
        for (std::uint32_t round = 0;; ++round) {
            // Sequentially consistent: the load half of the waiter's side of the Dekker pair with Retire (front_waiters
            // counted above, then `played` read), so Retire skips the notify only when no waiter can miss the store.
            const std::uint64_t now = played.load(std::memory_order_seq_cst);
            if (now >= target) {
                Common::ThreadBudget::SpinEnd(spin);
                front_waiters.fetch_sub(1, std::memory_order_seq_cst);
                return true;
            }
            if (round < spins) {
                Detail::Relax();
                continue;
            }
            Common::ThreadBudget::SpinEnd(spin);
            played.wait(now, std::memory_order_acquire);
        }
    }
    /// Threads inside WaitForAllPosted's wait right now (diagnostic; the tests).
    [[nodiscard]] std::uint32_t FrontWaiters() const {
        return front_waiters.load(std::memory_order_acquire);
    }

    /// E: runs `function(argument)` on R and returns when it ran; rethrows what it threw. In place (counted) when R does not
    /// run or the caller is R.
    void Lend(void (*function)(void*), void* argument) {
        ThrowIfFatalHalt();
        if (!Running() || OnRender()) [[unlikely]] {
            Detail::Add(counters.in_place, 1);
            function(argument);
            return;
        }
        if (!OnLender()) [[unlikely]] {
            AdoptLender();
        }
        const std::uint64_t number = Push(function, argument);
        if (clock != nullptr) {
            Detail::Add(counters.lent, 1);
        }
        Park(number);
        if (timed_packets) {
            const std::uint64_t now = clock();
            const std::uint64_t end = last_end.load(std::memory_order_relaxed);
            Detail::Add(counters.hop_out, now > end ? now - end : 0);
        }
        RethrowKept();
        ThrowIfFatalHalt();
    }
    /// E: Lend with a callable that lives until it returns.
    template <class F>
    void LendCallable(F& callable) {
        Lend([](void* context) { (*static_cast<F*>(context))(); }, &callable);
    }

    /// E: posts without a park (E4's run-ahead; the tests). Waits for room when the ring is full. Returns the number. With
    /// no running R the function runs in place (counted). An exception it throws on R is kept for E's next Lend or Drain.
    std::uint64_t Post(void (*function)(void*), void* argument) {
        if (!Running() || OnRender()) [[unlikely]] {
            Detail::Add(counters.in_place, 1);
            function(argument);
            return 0;
        }
        if (!OnLender()) [[unlikely]] {
            AdoptLender();
        }
        if (clock != nullptr) {
            Detail::Add(counters.posted, 1);
        }
        return Push(function, argument);
    }
    /// E: waits until R played packet `number` (a catch-up before E touches what R owns, or room for a payload slot of a
    /// posted packet). Returns whether it had to wait (counted). Does not rethrow: the next Lend or Drain does.
    bool WaitPlayed(std::uint64_t number) {
        if (number == 0 || !Running() || played.load(std::memory_order_acquire) >= number) {
            return false;
        }
        Detail::Add(counters.catch_up_waits, 1);
        Park(number);
        return true;
    }
    /// PD2-E5-D1: WaitPlayed, returning the ticks E slept inside it (0 when it did not wait, spun only, or the statistics
    /// clock is off), for the caller to charge to its site.
    std::uint64_t WaitPlayedSlept(std::uint64_t number) {
        return WaitPlayedTimed(number).slept;
    }
    /// WaitPlayedSlept, also saying whether E waited at all (R was behind: counted as catch_up_waits), which the slept
    /// ticks cannot tell (0 also for a spin or with the clock off). DC3-F1 (docs/critical-path-study.md 10.171 item 3):
    /// a caller's wait counter counts only these.
    struct Waited {
        bool waited{};
        std::uint64_t slept{};
    };
    Waited WaitPlayedTimed(std::uint64_t number) {
        if (number == 0 || !Running() || played.load(std::memory_order_acquire) >= number) {
            return {};
        }
        Detail::Add(counters.catch_up_waits, 1);
        return {true, Park(number)};
    }
    /// Whether R played everything E posted (E only).
    [[nodiscard]] bool CaughtUp() const {
        return played.load(std::memory_order_acquire) >= next_number;
    }

    /// E: waits until every posted packet is played; rethrows a kept exception.
    void Drain() {
        if (next_number != 0 && Running()) {
            Park(next_number);
        }
        RethrowKept();
        ThrowIfFatalHalt();
    }

    /// An entry R and E share (render_thread=verify): counts a call that breaks the hand-off. See the header comment.
    /// Returns what it counted.
    enum class Owner : std::uint8_t { Ok, OnE, OnR, Third };
    Owner CheckOwner() const {
        const bool lent_playing = playing.load(std::memory_order_relaxed) != 0;
        if (OnRender()) {
            if (!lent_playing) {
                Detail::Add(counters.owner_on_r, 1);
                return Owner::OnR;
            }
        } else if (lent_playing) {
            const bool on_e = OnLender();
            Detail::Add(on_e ? counters.owner_on_e : counters.owner_third, 1);
            return on_e ? Owner::OnE : Owner::Third;
        }
        return Owner::Ok;
    }
    /// render_thread=on: a thread that is neither E nor R entering what R uses, once E is known (counted as owner_third).
    /// Whether R plays a packet or not: E records while R is idle, so a third thread then races E instead (a syncpoint
    /// action's Composite, inventory 7.8). Exception (PD2-E4-B8): the split's front thread inside an interval protected
    /// by a full drain (OnFrontDrained()), provided R has played every posted packet and is not playing now. Returns
    /// whether it counted.
    bool CheckThirdThread() const {
        if (OnRender() || lender.load(std::memory_order_acquire) == 0 || OnLender()) {
            return false;
        }
        if (OnFrontDrained()) {
            // Read `played` before `posted_published`: a concurrent post cannot look caught up.
            const std::uint64_t done = played.load(std::memory_order_acquire);
            const std::uint64_t posted = posted_published.load(std::memory_order_acquire);
            if (done >= posted && playing.load(std::memory_order_relaxed) == 0) {
                return false;
            }
        }
        Detail::Add(counters.owner_third, 1);
        return true;
    }

private:
    std::uint64_t Push(void (*function)(void*), void* argument) {
        const std::uint64_t number = ++next_number;
        const Packet packet{number, function, argument, timed_packets ? clock() : 0};
        if (!ring.TryPushRelease(packet)) [[unlikely]] {
            // Full (only with Post): wait for R to take one.
            Detail::Add(counters.ring_full, 1);
            do {
                Park(number - Capacity);
            } while (!ring.TryPushRelease(packet));
        }
        // The ledger's image retire pairs this publication with its epoch before sampling the last post;
        // it also serves as the seq_cst store half of Dekker's wakeup (WaitForPacket reads it with seq_cst).
        posted_published.store(number, std::memory_order_seq_cst);
        WakeRender();
        if (clock != nullptr) {
            std::uint64_t seen = counters.high_water.load(std::memory_order_relaxed);
            const std::uint64_t size = ring.SizeIfAbove(seen);
            while (size > seen && !counters.high_water.compare_exchange_weak(seen, size, std::memory_order_relaxed)) {
            }
        }
        return number;
    }

    /// E: waits until `played` reaches `number`. Returns the ticks spent asleep (stats clock on; else 0), also added to
    /// `counters.e_sleep_ticks`. With the clock off the only extra work is the null test.
    std::uint64_t Park(std::uint64_t number) {
        std::uint64_t slept = 0;
        std::uint64_t spin = 0; // the overlay's thread rows (common/thread_budget.h): stamped at the spin's edges only
        const bool use_mwaitx = spins >= 256 && Common::SpinMwaitxEnabled();
        const std::uint32_t mwait_budget = use_mwaitx ? (64u + (spins >> 7)) : spins;
        for (std::uint32_t round = 0;; ++round) {
            const std::uint64_t cur_played = played.load(std::memory_order_acquire);
            if (cur_played >= number) {
                Common::ThreadBudget::SpinEnd(spin);
                if (slept != 0) {
                    Detail::Add(counters.e_sleep_ticks, slept);
                }
                return slept;
            }
            if (round < mwait_budget) {
                if (round == 0) {
                    spin = Common::ThreadBudget::SpinBegin();
                }
                if (use_mwaitx && round >= 64) {
                    (void)Common::MonitorWaitU64Change(played, cur_played, 12000u);
                } else {
                    Detail::Relax();
                }
                continue;
            }
            Common::ThreadBudget::SpinEnd(spin);
            e_sleeping.store(true, std::memory_order_seq_cst);
            const std::uint32_t seen = e_wake.load(std::memory_order_seq_cst);
            if (played.load(std::memory_order_seq_cst) < number) {
                if (clock != nullptr) {
                    Detail::Add(counters.e_slept, 1);
                    const std::uint64_t start = clock();
                    e_wake.wait(seen, std::memory_order_seq_cst);
                    const std::uint64_t end = clock();
                    slept += end > start ? end - start : 0;
                } else {
                    e_wake.wait(seen, std::memory_order_seq_cst);
                }
            }
            e_sleeping.store(false, std::memory_order_relaxed);
            round = 0;
        }
    }

    void WakeRender() {
        if (r_sleeping.load(std::memory_order_seq_cst)) {
            r_wake.fetch_add(1, std::memory_order_seq_cst);
            r_wake.notify_one();
        }
    }
    void WakeEngine() {
        if (e_sleeping.load(std::memory_order_seq_cst)) {
            e_wake.fetch_add(1, std::memory_order_seq_cst);
            e_wake.notify_one();
        }
    }

    void RethrowKept() {
        if (kept_error != nullptr) [[unlikely]] {
            Detail::Add(counters.errors, 1);
            std::rethrow_exception(std::exchange(kept_error, nullptr));
        }
    }

    /// R: plays packets until Stop with nothing left.
    void Loop() {
        std::uint64_t idle_start = timed_packets ? clock() : 0;
        Packet packet;
        for (;;) {
            if (!ring.TryPop(packet)) {
                if (stopping.load(std::memory_order_seq_cst) && !ring.HasPacket()) {
                    break;
                }
                WaitForPacket();
                continue;
            }
            if (fatal_halt.load(std::memory_order_acquire)) [[unlikely]] {
                // Retire skipped packets as well, so E and the front can leave their waits.
                Retire(packet.number);
                continue;
            }
            const std::uint64_t start = timed_packets ? clock() : 0;
            if (timed_packets) {
                Detail::Add(counters.r_idle, start - idle_start);
                Detail::Add(counters.hop_in, start > packet.posted ? start - packet.posted : 0);
            }
            playing.store(packet.number, std::memory_order_relaxed);
            try {
                packet.function(packet.argument);
            } catch (...) {
                // Kept for E (the lend rethrows it); a second one before E took the first is counted.
                if (kept_error == nullptr) {
                    kept_error = std::current_exception();
                } else {
                    Detail::Add(counters.errors_dropped, 1);
                }
            }
            playing.store(0, std::memory_order_relaxed);
            if (timed_packets) {
                const std::uint64_t end = clock();
                Detail::Add(counters.r_busy, end - start);
                Detail::Add(counters.play, end - start);
                last_end.store(end, std::memory_order_relaxed);
                idle_start = end;
            }
            Retire(packet.number);
        }
    }

    void Retire(std::uint64_t number) {
        played.store(number, std::memory_order_seq_cst);
        // A thread in WaitForAllPosted (the split's front at a drain) counts itself in front_waiters before it reads
        // `played` (both seq_cst): with none counted, none can sleep on the old value. The notify is a WakeByAddressAll
        // per packet on Windows otherwise, with nobody waiting almost always.
        if (front_waiters.load(std::memory_order_seq_cst) != 0) [[unlikely]] {
            played.notify_all();
        }
        WakeEngine();
    }

    /// R: spins, then sleeps until a packet or Stop.
    void WaitForPacket() {
        // The overlay's thread rows (common/thread_budget.h): R's spin between packets, stamped at its edges only.
        std::uint64_t spin = Common::ThreadBudget::SpinBegin();
        const bool use_mwaitx = spins >= 256 && Common::SpinMwaitxEnabled();
        const std::uint32_t limit = use_mwaitx ? (64u + (spins >> 7)) : spins;
        const std::uint64_t cur_head = ring.HeadRelaxed();
        for (std::uint32_t round = 0; round < limit; ++round) {
            if (ring.HasPacket() || stopping.load(std::memory_order_relaxed)) {
                Common::ThreadBudget::SpinEnd(spin);
                return;
            }
            if (use_mwaitx && round >= 64) {
                if (Common::MonitorWaitU64Change(ring.TailAtomic(), cur_head, 12000u)) {
                    Common::ThreadBudget::SpinEnd(spin);
                    return;
                }
            } else {
                Detail::Relax();
            }
        }
        Common::ThreadBudget::SpinEnd(spin);
        r_sleeping.store(true, std::memory_order_seq_cst);
        const std::uint32_t seen = r_wake.load(std::memory_order_seq_cst);
        // Check posted_published (seq_cst) as the load half of Dekker paired with Push's posted_published.store(seq_cst).
        if (ring.HeadRelaxed() == posted_published.load(std::memory_order_seq_cst) && !ring.HasPacket() &&
            !stopping.load(std::memory_order_seq_cst)) {
            if (clock != nullptr) {
                Detail::Add(counters.r_slept, 1);
            }
            r_wake.wait(seen, std::memory_order_seq_cst);
        }
        r_sleeping.store(false, std::memory_order_relaxed);
    }

    Counters& counters;
    const Clock clock;
    const std::uint32_t spins;
    const bool timed_packets; ///< clock != nullptr and the packets are stamped (see the constructor)

    Ring<Capacity> ring;
    // E's per-packet writes and R's per-packet writes on separate cache lines (each packet moved one shared line both
    // ways). front_waiters, written only by a waiting front, sits with R's group: R reads it at every Retire.
    alignas(64) std::uint64_t next_number{0}; ///< E's
    std::atomic<std::uint64_t> posted_published{0}; ///< E's next_number, published for other threads
    std::atomic<std::uint64_t> guest_write_mark{0}; ///< N1: E's, see PublishGuestWriteMark
    alignas(64) std::atomic<std::uint64_t> played{0};
    std::atomic<std::uint32_t> front_waiters{0}; ///< threads past the early return of WaitForAllPosted
    std::atomic<std::uint64_t> playing{0};  ///< the packet R plays, 0 between packets (owner checks)
    std::atomic<std::uint64_t> last_end{0}; ///< clock when R ended the last packet (published by `played`)
    std::exception_ptr kept_error;          ///< R writes before `played`, E reads after it
    alignas(64) std::atomic<bool> r_sleeping{false};
    std::atomic<std::uint32_t> r_wake{0};
    alignas(64) std::atomic<bool> e_sleeping{false};
    std::atomic<std::uint32_t> e_wake{0};
    std::atomic<bool> stopping{false};
    std::atomic<bool> running{false};
    std::atomic<std::uint64_t> lender{0}; ///< E's Detail::ThreadToken (AdoptLender); 0 before any
    std::thread thread;
};

/// PD2-E5-S1: staging request routing for StagingBufferPool. Under render_thread=on (shared), only the current E
/// thread (Channel::OnLender) may take the lock-free stream buffer path; R, any third thread, fallback, deferred,
/// non-upload or oversized requests take the pool mutex in Request().
enum class StagingRoute : std::uint8_t { StreamNoLock, CacheLocked };

[[nodiscard]] constexpr StagingRoute RouteStagingRequest(bool shared, bool on_stream_owner, bool deferred,
                                                         bool is_upload, std::size_t size,
                                                         std::size_t region_size) noexcept {
    if (!deferred && is_upload && size <= region_size && (!shared || on_stream_owner)) {
        return StagingRoute::StreamNoLock;
    }
    return StagingRoute::CacheLocked;
}

/// PD2-E4-B1: a mutex taken only once an object is shared by E and the render thread (render_thread=on: Share() before
/// either thread uses it); with every other mode Lock() takes nothing (one test of a bool, set before any use).
class SharedGuard {
public:
    void Share() noexcept {
        is_stream_owner = nullptr;
        owner_context = nullptr;
        shared = true;
    }
    void Share(bool (*on_owner)(const void*) noexcept, const void* context) noexcept {
        is_stream_owner = on_owner;
        owner_context = context;
        shared = true;
    }
    [[nodiscard]] bool Shared() const noexcept {
        return shared;
    }
    [[nodiscard]] bool OnStreamOwner() const noexcept {
        return !shared || (is_stream_owner != nullptr && is_stream_owner(owner_context));
    }
    [[nodiscard]] std::unique_lock<std::mutex> Lock() {
        return shared ? std::unique_lock<std::mutex>{mutex} : std::unique_lock<std::mutex>{};
    }

private:
    bool shared{};
    bool (*is_stream_owner)(const void*) noexcept {};
    const void* owner_context{};
    std::mutex mutex;
};

/// PD2-E4-B2: one executor at a time for a queue of requests (GPU::Impl::TickWork's sync requests, which E, the render
/// thread and the GPU thread may all tick), and no request left without a tick: a caller that finds the server busy
/// returns, and the server, after it lets go, looks at the queue again and serves once more if a request came. Dekker on
/// two sequentially consistent atomics: the requester stores its "pending" before it tries the server; the server
/// releases before it loads "pending"; one of them sees the other. Completions follow the queue's order.
class ExclusiveServer {
public:
    /// `serve()` empties the queue; `pending()` loads the requests' flag (sequentially consistent, set by the requester
    /// before its tick).
    template <class Serve, class Pending>
    void ServeUntilEmpty(Serve&& serve, Pending&& pending) {
        for (;;) {
            if (busy.exchange(true, std::memory_order_seq_cst)) {
                return; // the server serves it, now or after it lets go
            }
            serve();
            busy.store(false, std::memory_order_seq_cst);
            if (!pending()) {
                return;
            }
        }
    }

private:
    std::atomic<bool> busy{false};
};

/// PD2-E4-B3: E stamps staging and buffers with the scheduler's current tick while it prepares a posted draw; the render
/// thread records that draw later. A submission between the stamp and the recording would let the stamped tick complete
/// before the commands that use it exist. The gate keeps them apart (Dekker, sequentially consistent): the render thread
/// submits only while E is not preparing, and E starts preparing only after a submission in progress ended.
class SubmitGate {
public:
    /// E, before it reads a tick for a posted draw: waits for a submission in progress, then holds new ones off.
    void BeginPrepare() {
        preparing.store(true, std::memory_order_seq_cst);
        while (submitting.load(std::memory_order_seq_cst)) {
            Detail::Relax();
        }
    }
    /// E, after the post (the render thread knows the packet from then on).
    void EndPrepare() {
        preparing.store(false, std::memory_order_release);
    }
    [[nodiscard]] bool Preparing() const {
        return preparing.load(std::memory_order_seq_cst);
    }
    /// The render thread: true when it may submit now; EndSubmit after the submission.
    [[nodiscard]] bool TryBeginSubmit() {
        submitting.store(true, std::memory_order_seq_cst);
        if (preparing.load(std::memory_order_seq_cst)) {
            submitting.store(false, std::memory_order_release);
            return false;
        }
        return true;
    }
    void EndSubmit() {
        submitting.store(false, std::memory_order_release);
    }

private:
    // Separate cache lines: E writes `preparing` on every posted draw and R writes `submitting` at catch-up flushes.
    alignas(64) std::atomic<bool> preparing{false};
    alignas(64) std::atomic<bool> submitting{false};
};

/// PD2-E4-B2 (third round): which cache locks the calling thread holds, kept at every site that takes the buffer or texture
/// cache's mutex (one marker next to each lock). A wait for the render thread asks this, not whether E prepares a draw:
/// the render thread can take those mutexes (the query drain reaches the fence manager's ShouldFlush), so E waiting with
/// one held would deadlock. Thread-local: each thread its own count.
class CacheLockMark {
public:
    CacheLockMark() noexcept {
        ++depth;
    }
    ~CacheLockMark() {
        --depth;
    }
    CacheLockMark(const CacheLockMark&) = delete;
    CacheLockMark& operator=(const CacheLockMark&) = delete;
    [[nodiscard]] static bool Held() noexcept {
        return depth != 0;
    }

private:
    static inline thread_local std::uint32_t depth{0};
};

/// PD2-E4-B3 (fourth round): what the render thread has concluded, for publishing a cap from a wait it makes. R may
/// publish its open tick only when every command that uses a tick E stamped is already recorded: inside a lent body (E
/// parked after catching R up, nothing posted after it), or in a played packet once its replay is done and nothing was
/// posted after it. Before the replay (a query Finish from PrepareCounter submits and waits on the last posted packet)
/// the packet's commands are not recorded yet, so the open tick is no cap. Explicit state, set by the code that runs the
/// body, never inferred from the packet counters alone. Thread-local: only the render thread sets it.
class RenderCap {
public:
    /// Around a lent body run by the render thread.
    class [[nodiscard]] LentBody {
    public:
        LentBody() noexcept : before{lent} {
            lent = true;
        }
        ~LentBody() {
            lent = before;
        }
        LentBody(const LentBody&) = delete;
        LentBody& operator=(const LentBody&) = delete;

    private:
        bool before;
    };

    /// Around a played (posted) packet; Done() once its commands, E's replayed ones included, are recorded.
    class [[nodiscard]] Played {
    public:
        Played() noexcept : before_playing{playing}, before_done{replay_done} {
            playing = true;
            replay_done = false;
        }
        ~Played() {
            playing = before_playing;
            replay_done = before_done;
        }
        Played(const Played&) = delete;
        Played& operator=(const Played&) = delete;
        void Done() noexcept {
            replay_done = true;
        }

    private:
        bool before_playing;
        bool before_done;
    };

    /// `preparing`: E is inside a draw's half (SubmitGate). `nothing_posted_after`: the playing packet is the last posted.
    [[nodiscard]] static bool MayPublish(bool preparing, bool nothing_posted_after) noexcept {
        if (preparing) {
            return false;
        }
        if (lent) {
            return true;
        }
        return playing && replay_done && nothing_posted_after;
    }
    /// The calling thread plays a posted packet whose commands are recorded (Done). docs/critical-path-study.md 10.152 SB2
    /// rule 3: a commit after Done takes the packet's own download lot, one before it does not.
    [[nodiscard]] static bool PlayedDone() noexcept {
        return playing && replay_done;
    }

private:
    static inline thread_local bool lent{false};
    static inline thread_local bool playing{false};
    static inline thread_local bool replay_done{false};
};

/// PD2-E4-B3 (second round): the ticks E may treat as complete. E stamps staging, buffers and their write ticks with the
/// tick it sees while it prepares a posted draw; the render thread records that draw later, possibly in a later tick, and
/// any submission the render thread makes in between (a periodic one, an ASTC flush, a query Finish) completes the
/// stamped tick before the recording. So E's view of completion is capped: a tick T counts as complete for E only when a
/// cap C > T was published at a moment when the render thread had played everything E posted (and E was not preparing),
/// and C itself completed: every stamp made before that moment was recorded in a tick <= C. Whatever submits, nothing E
/// stamped is freed before the commands that use it exist and ran.
class CappedTicks {
public:
    /// How many published caps are kept for the answers below (older ones are covered by the completion mark).
    static constexpr std::size_t kHistory = 32;

    /// At a caught-up moment (R played every posted packet, E not preparing): `current` is the open tick then. Writers
    /// are E (a catch-up, the first post) and R (a lent body, the last posted packet after its replay): E publishes only
    /// after seeing R played everything, R only inside a packet, so they never overlap; a spin flag still serializes the
    /// ring in case they do (counted nowhere: it only orders two stores).
    void Publish(std::uint64_t current) {
        if (current <= cap.load(std::memory_order_acquire)) [[likely]] {
            return;
        }
        while (writing.test_and_set(std::memory_order_acquire)) {
        }
        const std::uint64_t newest = cap.load(std::memory_order_relaxed);
        if (current > newest) {
            const std::uint64_t n = count.load(std::memory_order_relaxed);
            history[n % kHistory].store(current, std::memory_order_relaxed);
            count.store(n + 1, std::memory_order_release);
            cap.store(current, std::memory_order_release);
        }
        writing.clear(std::memory_order_release);
    }
    [[nodiscard]] std::uint64_t Cap() const {
        return cap.load(std::memory_order_acquire);
    }
    /// E, at a caught-up moment before it stamps ticks for a posted draw: the first call arms the cap (until then Free is
    /// the device's own answer). `current` is the open tick then, as in Publish.
    void Arm(std::uint64_t current) {
        Publish(current);
    }
    /// A caught-up moment that is not E's first post (a catch-up entry, a wait's progress hook): moves an armed cap and
    /// leaves an unarmed one alone. Before the first post nothing is stamped for the render thread, and a cap published
    /// at startup would make every completion wait for a tick that is still open.
    void Advance(std::uint64_t current) {
        if (Cap() != 0) {
            Publish(current);
        }
    }

    /// The smallest published cap above `tick` still in the history, 0 when none is. Any published cap C > T covers a
    /// stamp T: the open tick only grows, so a stamp below C was made before C's caught-up moment and recorded in a tick
    /// <= C. A slot overwritten during the scan holds a later (larger) cap: still a published one, only less tight.
    [[nodiscard]] std::uint64_t CapAbove(std::uint64_t tick) const {
        const std::uint64_t n = count.load(std::memory_order_acquire);
        const std::uint64_t first = n > kHistory ? n - kHistory : 0;
        for (std::uint64_t i = first; i < n; ++i) {
            const std::uint64_t value = history[i % kHistory].load(std::memory_order_relaxed);
            if (value > tick) {
                return value;
            }
        }
        return 0;
    }

    /// Whether a stamped tick is complete for E. `complete(tick)` is the device's own answer. A stamp below a cap known
    /// complete costs one load; otherwise the answer is the smallest published cap above it, not the newest one.
    template <class Complete>
    [[nodiscard]] bool Free(std::uint64_t tick, Complete&& complete) const {
        if (tick == 0) {
            // Never stamped (ticks start at 1): nothing recorded uses it. Without this a fresh query bank is never
            // "dead" before the first cap completes and the first clear of a session throws.
            return true;
        }
        if (Cap() == 0) {
            // Not armed: nothing was ever posted, every stamp so far is E's own recording (Arm comes before the first
            // post's stamps). The device's answer holds; without it nothing stamped at startup is ever free (a retire
            // loop that waits and drains would spin, fences would not signal, staging would only grow).
            return complete(tick);
        }
        if (tick < complete_mark.load(std::memory_order_acquire)) {
            return true;
        }
        const std::uint64_t c = CapAbove(tick);
        if (c == 0 || !complete(c)) {
            return false;
        }
        NoteComplete(c);
        return true;
    }

    /// What a wait for `tick` waits for: the smallest published cap above it (or a cap known complete), 0 when no cap
    /// above it was published yet (the caller first lets its thread publish one). Unarmed: the tick itself.
    [[nodiscard]] std::uint64_t WaitTarget(std::uint64_t tick) const {
        if (Cap() == 0) {
            return tick;
        }
        if (const std::uint64_t mark = complete_mark.load(std::memory_order_acquire); tick < mark) {
            return mark;
        }
        return CapAbove(tick);
    }

    /// The highest cap known complete (diagnostics and tests).
    [[nodiscard]] std::uint64_t CompleteMark() const {
        return complete_mark.load(std::memory_order_acquire);
    }

private:
    void NoteComplete(std::uint64_t c) const {
        std::uint64_t seen = complete_mark.load(std::memory_order_relaxed);
        while (c > seen && !complete_mark.compare_exchange_weak(seen, c, std::memory_order_release)) {
        }
    }

    std::atomic<std::uint64_t> cap{0};
    std::array<std::atomic<std::uint64_t>, kHistory> history{};
    std::atomic<std::uint64_t> count{0};
    mutable std::atomic<std::uint64_t> complete_mark{0}; ///< raised by readers that saw a cap complete
    std::atomic_flag writing = ATOMIC_FLAG_INIT;
};

/// The split's front ("GPU" thread), marked once at its start: after a drain it uses the rasterizer (AGENTS.md 4), and
/// under render_thread=on its entries catch the render thread up first, whatever wait brought it there.
inline thread_local bool front_thread{false};
inline void MarkFrontThread() noexcept {
    front_thread = true;
}
[[nodiscard]] inline bool OnFront() noexcept {
    return front_thread;
}
/// PD2-E4-B8: true on the split's front thread only while it is inside an interval protected by a full drain
/// (GpuSplit::Drain waited for E to consume everything sent and for R to play every posted packet), cleared as soon as
/// the front commits or publishes more work or the split starts/stops. Thread-local so another thread (e.g. a syncpoint
/// action's Composite) is never accepted while the front is in its drained interval.
inline thread_local bool front_drained{false};
inline void EnterFrontDrain() noexcept {
    front_drained = true;
}
inline void LeaveFrontDrain() noexcept {
    front_drained = false;
}
[[nodiscard]] inline bool OnFrontDrained() noexcept {
    return front_thread && front_drained;
}

/// Why E would post pending carry in a packet of its own (declared in video_core/session_lifecycle.h).
enum class CarriedFlush : std::uint8_t { Full, Idle, Drain, Count };

// The hooks the rasterizer arms while a render thread exists live in the session's registry
// (VideoCommon::SessionLifecycle::Current().Hooks(), docs/critical-path-study.md 10.7.2), armed at construction and
// cleared in shutdown phase 2 after the GPU and back threads are joined:
//  - front_drain (E4e): the split's front waits for the render thread at its drains (GpuSplit::Drain, WaitUntil);
//  - draw_thread: the thread that runs the GPU's methods changes (the split's back starts, or the front takes them back
//    after joining it); the function makes the calling thread E (Channel::AdoptLender). A bind is not enough:
//    GPU::BindChannel skips a bind to the channel already bound;
//  - flush_carried: the split's back flushes pending carry when it runs dry or the front requests a drain.
inline std::atomic<bool> front_asks_carried{false};
inline void FlushCarriedOnBack(CarriedFlush reason) {
    const auto& hook = SessionLifecycle::Current().Hooks().flush_carried;
    if (const auto function = hook.function.load(std::memory_order_acquire); function != nullptr) [[unlikely]] {
        function(hook.context.load(std::memory_order_relaxed), reason);
    }
}

/// Front: sample E's pending flag before waiting for R. E only clears it after posting or finishing the carry.
template <class WaitPosted, class Pause>
bool WaitForPostedAndCarried(const std::atomic<bool>& pending_carried, WaitPosted&& wait_posted, Pause&& pause) {
    struct ClearRequest {
        bool active{};
        ~ClearRequest() {
            if (active) {
                front_asks_carried.store(false, std::memory_order_release);
            }
        }
    };
    bool waited = false;
    for (;;) {
        const bool pending = pending_carried.load(std::memory_order_acquire);
        waited = wait_posted() || waited;
        ThrowIfFatalHalt();
        if (!pending) {
            return waited;
        }
        waited = true;
        ClearRequest request;
        for (std::uint32_t spins = 0; pending_carried.load(std::memory_order_acquire); ++spins) {
            ThrowIfFatalHalt();
            if (spins == 0) {
                front_asks_carried.store(true, std::memory_order_release);
                request.active = true;
            }
            pause(spins);
        }
    }
}

/// The thread that runs the methods from here on, before it runs any.
inline void TakeDrawThread() {
    const auto& hook = SessionLifecycle::Current().Hooks().draw_thread;
    if (const auto function = hook.function.load(std::memory_order_acquire); function != nullptr) [[unlikely]] {
        function(hook.context.load(std::memory_order_relaxed));
    }
}

/// The front, after its wait for the back: R plays everything the back posted. Returns whether it waited.
inline bool WaitForRenderAtDrain() {
    const auto& hook = SessionLifecycle::Current().Hooks().front_drain;
    if (const auto function = hook.function.load(std::memory_order_acquire); function != nullptr) [[unlikely]] {
        return function(hook.context.load(std::memory_order_relaxed));
    }
    ThrowIfFatalHalt();
    return false;
}

/// docs/critical-path-study.md 10.129 N1 (policy list_cut_render_wait, core/policy_registry.h, same values): how far the
/// split's front waits for R at a list cut, after the back reached the cut. All: every posted packet and E's carried
/// operations (WaitForRenderAtDrain, the wait before N1). Mark: only up to the guest write mark, the last packet that
/// carries a write R makes to guest memory without a loan (a report, a posted wait for idle's sync); what R plays after
/// it does not change the words the front reads. Verify: the mark's wait, then the front compares the entry's words
/// around the full wait it still owes.
enum class CutRenderWait : std::uint8_t { All = 0, Mark = 1, Verify = 2 };

[[nodiscard]] constexpr const char* CutRenderWaitName(CutRenderWait mode) {
    switch (mode) {
    case CutRenderWait::All:
        return "all";
    case CutRenderWait::Mark:
        return "mark";
    case CutRenderWait::Verify:
        return "verify";
    }
    return "?";
}

/// What the cut waits for. Pure: the caller reads `mark` after the back's `consumed` reached the cut (a report of an
/// entry before the cut is then in it; a newer one only makes the wait longer), and `played` after `mark`.
struct CutRenderPlan {
    std::uint64_t until{}; ///< the packet number R must have played (0: none to wait for)
    bool everything{};     ///< the wait before N1: every posted packet and E's carried operations
    bool compare{};        ///< verify: the front still owes the full wait, with the entry's words compared around it
};

[[nodiscard]] constexpr CutRenderPlan PlanCutRenderWait(CutRenderWait mode, std::uint64_t mark, std::uint64_t played) {
    if (mode == CutRenderWait::All) {
        return {0, true, false};
    }
    // R played the mark's packet: the guest words it writes are in memory, nothing to wait for.
    const std::uint64_t until = played >= mark ? 0 : mark;
    return {until, false, mode == CutRenderWait::Verify};
}

/// N1, the front: waits until R played packet `mark`. A report's mark is Posted() + 1 when E publishes it: the report
/// still sits in E's pending carried operations until the next post. While the mark is not posted and E still holds
/// carried operations, the front asks for them as WaitForPostedAndCarried does. Once E's flag is clear (E clears it after
/// posting them, or after running them itself when R was idle), nothing past what is posted now can carry the mark's
/// write: the wait ends there (it would never end at a number E does not post). Returns whether it waited.
template <std::size_t Capacity, class Pause>
bool WaitForMark(Channel<Capacity>& channel, const std::atomic<bool>& pending_carried, std::uint64_t mark,
                 Pause&& pause) {
    struct AskCarried {
        bool active{};
        ~AskCarried() {
            if (active) {
                front_asks_carried.store(false, std::memory_order_release);
            }
        }
    };
    bool waited = false;
    {
        AskCarried ask;
        for (std::uint32_t spins = 0; channel.Running() && channel.PostedPublished() < mark &&
                                      pending_carried.load(std::memory_order_acquire);
             ++spins) {
            ThrowIfFatalHalt();
            if (spins == 0) {
                front_asks_carried.store(true, std::memory_order_release);
                ask.active = true;
                waited = true;
            }
            pause(spins);
        }
    }
    // Read after the flag: E publishes a post before it clears the flag.
    const std::uint64_t target = (std::min)(mark, channel.PostedPublished());
    waited = channel.WaitForPlayed(target) || waited;
    ThrowIfFatalHalt();
    return waited;
}

/// N1, the counters of the "Render thread" line's list cut part (list_cut_render_wait other than all). Written by the
/// split's front at its cuts (relaxed: one writer), taken by the report.
struct CutWaitCounters {
    std::atomic<std::uint64_t> cuts{};      ///< cuts that waited for R by the mark
    std::atomic<std::uint64_t> behind{};    ///< ... that ended with R still behind (the candidates of verify)
    std::atomic<std::uint64_t> compared{};  ///< verify: candidates whose entry words were compared around the full wait
    std::atomic<std::uint64_t> uncovered{}; ///< verify: candidates not compared (no words to read: no coverage)
    std::atomic<std::uint64_t> disagree{};  ///< verify: compared entries whose words changed in the full wait (must be 0)

    struct Snapshot {
        std::uint64_t cuts{}, behind{}, compared{}, uncovered{}, disagree{};
    };
    [[nodiscard]] Snapshot Take() {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Snapshot s;
        s.cuts = take(cuts);
        s.behind = take(behind);
        s.compared = take(compared);
        s.uncovered = take(uncovered);
        s.disagree = take(disagree);
        return s;
    }
};
inline CutWaitCounters cut_counters;

/// The list cut part of the "Render thread" line: empty with the mode all (nothing is counted then).
[[nodiscard]] inline std::string FormatCutWait(const CutWaitCounters::Snapshot& s, CutRenderWait mode, double seconds) {
    if (mode == CutRenderWait::All) {
        return {};
    }
    const auto per_s = [seconds](std::uint64_t count) {
        return ShaderBuildStats::Fixed(seconds > 0.0 ? static_cast<double>(count) / seconds : 0.0, 0) + "/s";
    };
    std::string line = std::string{"; list_cut_render_wait="} + CutRenderWaitName(mode) + ": cuts " + per_s(s.cuts) +
                       ", ended with R still behind " + per_s(s.behind);
    if (mode == CutRenderWait::Verify) {
        line += "; verify: compared " + per_s(s.compared) + ", not compared (no coverage) " + per_s(s.uncovered) +
                ", disagree " + per_s(s.disagree) + " (must be 0)";
    }
    return line;
}

/// N1: a list cut's request to the front_drain hook, whose signature the session's registry fixes (bool(void*)): the
/// front sets it only around its call (WaitForRenderAtCut), on its own thread. Null: the hook waits for everything.
struct CutRequest {
    CutRenderWait mode{CutRenderWait::All};
    bool behind{}; ///< out: R still had posted packets or E carried operations to play when the cut's wait ended
};
inline thread_local CutRequest* cut_request{nullptr};

/// The front, after its wait for the back reached a list cut: WaitForRenderAtDrain with `request` for the hook. Without
/// a hook (no render thread) nothing is waited for and `request` stays as it is.
inline bool WaitForRenderAtCut(CutRequest& request) {
    struct Clear {
        ~Clear() {
            cut_request = nullptr;
        }
    } clear;
    cut_request = &request;
    return WaitForRenderAtDrain();
}

/// N1, the hook's side of a cut. The guest write mark is read here, after the caller's wait for the back reached the cut,
/// and `played` after it (PlanCutRenderWait). `wait_everything`: the hook's wait before N1 (the mode all; the split
/// does not send a request with it, it calls WaitForRenderAtDrain as before).
template <std::size_t Capacity, class WaitEverything, class Pause>
bool WaitAtCut(Channel<Capacity>& channel, const std::atomic<bool>& pending_carried, CutRequest& request,
               WaitEverything&& wait_everything, Pause&& pause) {
    const std::uint64_t mark = channel.GuestWriteMark();
    const CutRenderPlan plan = PlanCutRenderWait(request.mode, mark, channel.Played());
    if (plan.everything) {
        request.behind = false;
        return wait_everything();
    }
    const bool waited = plan.until != 0 && WaitForMark(channel, pending_carried, plan.until, pause);
    ThrowIfFatalHalt();
    request.behind = pending_carried.load(std::memory_order_acquire) || channel.Played() < channel.PostedPublished();
    return waited;
}

/// docs/critical-path-study.md 10.129 N2 (policy list_cut_target, core/policy_registry.h, same values): the ring position
/// a list cut waits for the split's back to reach. Sync: everything sent before the entry with the sync bit (the wait
/// before N2). Writer: only up to the last entry that may write guest memory through the GPU; the entries after it set
/// no page bit and write no word the front reads next. Verify: the wait of sync, with the entry classified once the back
/// passed the writer's target and again at the sync one; a difference is a disagreement.
enum class CutTarget : std::uint8_t { Sync = 0, Writer = 1, Verify = 2 };

[[nodiscard]] constexpr const char* CutTargetName(CutTarget mode) {
    switch (mode) {
    case CutTarget::Sync:
        return "sync";
    case CutTarget::Writer:
        return "writer";
    case CutTarget::Verify:
        return "verify";
    }
    return "?";
}

/// N2, pure: the position a cut noted at `write_position` waits for, the last writer being at `last_writer` (the
/// position after its entry; the front notes it after the commit, so never past write_position). `previous`: the
/// target before this cut, which a queued release (GpuSplit::NoteQueuedRelease) may have raised past the last writer:
/// the writer's target never lowers it, or the wait the acquire asked for would be lost. Sync, and verify (whose
/// effect is sync's), wait for everything sent, as before; a queued release is never past write_position.
[[nodiscard]] constexpr std::uint64_t PlanCutTarget(CutTarget mode, std::uint64_t previous, std::uint64_t write_position,
                                                    std::uint64_t last_writer) {
    if (mode != CutTarget::Writer) {
        return write_position;
    }
    const std::uint64_t writer = (std::min)(write_position, last_writer);
    return (std::max)(previous, writer);
}

/// N2: the kinds of ring entries the split's front sends (gpu_split.h Kind, without the engine switch and the wrap).
enum class CutRingEntry : std::uint8_t {
    Method,     ///< one engine method, not from a macro: the back sinks it when its method is not executable
    MacroWrite, ///< a macro's write: the back calls it (or applies it quietly) at once
    Multi,      ///< a run of words to one method: the back calls CallMultiMethod at once
    Call,       ///< a deferred function (a macro's draw, a puller release, a flush, a queued macro call...)
    MacroEnd,   ///< a front macro's end: clears the engine's native failure flags, nothing else
};

/// N2, pure: whether an entry may write guest memory through the GPU, so that it moves last_writer_position.
/// `other_engine`: the entry goes to an engine that is not the 3D one (an unknown engine is another one). `executable`:
/// the method's execution_mask bit (Method, MacroWrite and Multi). Conservative on purpose (10.129: a draw counts, since a
/// draw with written storage marks pages too): only a 3D method the back sinks is a pure register write. A 3D macro write
/// or run is not, even with its method not executable: both reach Maxwell3D::ProcessDirtyRegisters at once, which issues
/// an instanced draw left deferred by an earlier draw.end. A call is not classified, and MacroEnd writes no memory.
[[nodiscard]] constexpr bool CutWriterEntry(CutRingEntry kind, bool other_engine, bool executable) {
    switch (kind) {
    case CutRingEntry::Call:
        return true;
    case CutRingEntry::MacroEnd:
        return false;
    case CutRingEntry::Method:
    case CutRingEntry::MacroWrite:
    case CutRingEntry::Multi:
        break;
    }
    if (other_engine) {
        return true;
    }
    return kind != CutRingEntry::Method || executable;
}

/// N2, the counters of the "List cut target" line (list_cut_target other than sync). Written by the split's front at
/// its cuts (relaxed: one writer), taken by the report.
struct CutTargetCounters {
    std::atomic<std::uint64_t> cuts{};      ///< cuts noted
    std::atomic<std::uint64_t> shortened{}; ///< ... whose writer's target is before the sync one (writer reads earlier)
    std::atomic<std::uint64_t> compared{};  ///< verify: cuts left with the back between the two targets, classified twice
    std::atomic<std::uint64_t> uncovered{}; ///< verify: such cuts not compared (no classification to read: no coverage)
    std::atomic<std::uint64_t> disagree{};  ///< verify: compared entries classified differently at the two targets (must be 0)

    struct Snapshot {
        std::uint64_t cuts{}, shortened{}, compared{}, uncovered{}, disagree{};
    };
    [[nodiscard]] Snapshot Take() {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Snapshot s;
        s.cuts = take(cuts);
        s.shortened = take(shortened);
        s.compared = take(compared);
        s.uncovered = take(uncovered);
        s.disagree = take(disagree);
        return s;
    }
};
inline CutTargetCounters cut_target_counters;

/// The "List cut target" line: empty with the mode sync (nothing is counted then).
[[nodiscard]] inline std::string FormatCutTarget(const CutTargetCounters::Snapshot& s, CutTarget mode, double seconds) {
    if (mode == CutTarget::Sync) {
        return {};
    }
    const auto per_s = [seconds](std::uint64_t count) {
        return ShaderBuildStats::Fixed(seconds > 0.0 ? static_cast<double>(count) / seconds : 0.0, 0) + "/s";
    };
    std::string line = std::string{"List cut target (docs/critical-path-study.md 10.129 N2, list_cut_target="} +
                       CutTargetName(mode) + "): cuts " + per_s(s.cuts) + ", the last writer before the sync position " +
                       per_s(s.shortened);
    if (mode == CutTarget::Verify) {
        line += "; verify: compared " + per_s(s.compared) + ", not compared (no coverage) " + per_s(s.uncovered) +
                ", disagree " + per_s(s.disagree) + " (must be 0)";
    }
    return line;
}

/// The thread-local state E lends to R with a packet. Each Slot is a type with `using Type = ...;` and
/// `static Type& Get();` naming one thread-local of the calling thread.
template <class... Slot>
class LentIdentity {
public:
    /// Copies the calling thread's values.
    void Capture() {
        values = std::tuple<typename Slot::Type...>{Slot::Get()...};
    }
    /// Writes them into the calling thread's.
    void Apply() const {
        ApplyImpl(std::index_sequence_for<Slot...>{});
    }

    /// E: lends `body` to R as E: R runs it with E's values, and E gets R's values back after it (an exception included);
    /// R's own values are restored after the packet.
    template <std::size_t Capacity, class F>
    static void Lend(Channel<Capacity>& channel, F& body) {
        struct Hop {
            LentIdentity carried;
            F& body;
        };
        Hop hop{{}, body};
        hop.carried.Capture();
        struct BackToE {
            const LentIdentity& carried;
            ~BackToE() {
                carried.Apply();
            }
        } back_to_e{hop.carried};
        channel.Lend(
            [](void* context) {
                Hop& h = *static_cast<Hop*>(context);
                LentIdentity own;
                own.Capture();
                h.carried.Apply();
                struct Restore {
                    Hop& h;
                    LentIdentity& own;
                    ~Restore() {
                        h.carried.Capture();
                        own.Apply();
                    }
                } restore{h, own};
                h.body();
            },
            &hop);
    }

private:
    template <std::size_t... I>
    void ApplyImpl(std::index_sequence<I...>) const {
        ((Slot::Get() = std::get<I>(values)), ...);
    }
    std::tuple<typename Slot::Type...> values{};
};

/// The "Render thread" line (Perf group, basic level), printed while the policy is not off.
[[nodiscard]] inline std::string FormatLine(const Counters::Snapshot& s, std::size_t capacity, double ticks_per_us,
                                            double seconds) {
    using ShaderBuildStats::Fixed;
    const auto per_second = [&](std::uint64_t value) {
        return Fixed(seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0, 0) + "/s";
    };
    const auto us_per_lent = [&](std::uint64_t ticks) {
        return Fixed(ticks_per_us > 0.0 && s.lent != 0
                         ? static_cast<double>(ticks) / ticks_per_us / static_cast<double>(s.lent)
                         : 0.0,
                     2);
    };
    const auto ms_per_second = [&](std::uint64_t ticks) {
        return Fixed(ticks_per_us > 0.0 && seconds > 0.0 ? static_cast<double>(ticks) / ticks_per_us / 1000.0 / seconds
                                                         : 0.0,
                     1);
    };
    const auto percent = [&](std::uint64_t ticks) {
        return Fixed(ticks_per_us > 0.0 && seconds > 0.0 ? 100.0 * static_cast<double>(ticks) / ticks_per_us /
                                                               (seconds * 1e6)
                                                         : 0.0,
                     1) +
               "%";
    };
    // docs/back-thread-split-plan.md 3.38: the per-packet times are n/a when the packets were not stamped.
    const auto timed = [&](const std::string& text) { return s.packets_timed ? text : std::string{"n/a"}; };
    return std::string{"Render thread (PD-2 E2, draw-path-plan 29, render_thread="} + ModeName(s.mode) +
           "): packets lent " +
           per_second(s.lent) + ", packets posted " + per_second(s.posted) + ", run in place " + per_second(s.in_place) +
           "; us per lent draw: post to R start " + timed(us_per_lent(s.hop_in)) + ", R running " +
           timed(us_per_lent(s.play)) + ", R end to E resumed " + timed(us_per_lent(s.hop_out)) + "; R busy " +
           timed(percent(s.r_busy)) + ", idle " + timed(percent(s.r_idle)) + ", R slept " + per_second(s.r_slept) + ", E slept " + per_second(s.e_slept) + " (" + ms_per_second(s.e_sleep_ticks) + " ms/s)" +
           "; ring high-water " + std::to_string(s.high_water) + " of " + std::to_string(capacity) + ", full " +
           per_second(s.ring_full) + ", E caught R up " + per_second(s.catch_up_waits) +
           "; exceptions rethrown on E " + std::to_string(s.errors) + ", dropped " + std::to_string(s.errors_dropped) +
           "; owner checks (must be 0, process): on E " + std::to_string(s.owner_on_e) + ", on R " +
           std::to_string(s.owner_on_r) + ", third thread " + std::to_string(s.owner_third) + ", draws off R " +
           std::to_string(s.draws_off_render);
}

} // namespace VideoCommon::RenderThread

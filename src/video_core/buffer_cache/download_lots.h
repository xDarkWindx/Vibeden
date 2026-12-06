// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>

#include "common/common_types.h"
#include "common/range_sets.h"

// docs/critical-path-study.md 10.152 SB2 (foundation, policy download_lots), with the correction of 10.154 (no fusion on the
// render thread) and SB2-B1 of 10.159 in the form accepted by 10.163 section 3. The buffer cache's download lots (the fence's,
// BufferCache::uncommitted_gpu_modified_ranges, and the early copy's, early_pending) by packet position:
//  1. An addition the back makes while it prepares posted packet q goes to q's pending lot, not to the cache's. Before it uses
//     q's slot, under the buffer cache's lock it already holds, the back folds into the cache's lots every pending lot of a
//     packet it sees played (SB2-B1): the ring keeps only packets not played yet when the back adds, at most one per slot of
//     the render thread's packet ring, and the slot is the packet's own.
//  2. A subtraction by the back or a guest core comes after every pending addition in real time: it takes from every pending
//     lot. One by the render thread playing r, or by the fence thread, takes only from the lots of packets up to its position
//     (the cache's, and pending lots of packets already played that no addition folded yet): the others are of packets the
//     GPU runs after it.
//  3. Whoever commits (the fence, under the locks it already takes) takes the cache's lot and the pending lots up to its
//     position. On the render thread inside packet p that is p once p's commands are recorded (RenderCap::Played::Done),
//     p - 1 before.
// Pure: the cache calls these under its mutex; the tests drive them alone (src/tests/video_core/download_lots.cpp).
namespace VideoCommon::DownloadLots {

/// The policy download_lots (core/policy_registry.h DownloadLots has the same values).
enum class Mode : std::uint8_t { Direct = 0, Positional = 1 };

/// The lots kept by position.
enum class Kind : std::uint8_t { Download = 0, Early = 1 };
inline constexpr std::size_t kKinds = 2;

/// A subtraction reach or a position past every packet.
inline constexpr std::uint64_t kEverything = (std::numeric_limits<std::uint64_t>::max)();

/// The slots of the render thread's packet ring (render_thread.h RingCapacity; the rasterizer checks they agree).
inline constexpr std::size_t kSlots = 1024;

/// Set once by the fence thread when it starts (fence_manager.h), its own: a subtraction there acts at the played position.
inline thread_local bool fence_thread{false};

/// Where the calling thread stands, read by the rasterizer's probe under the buffer cache's lock.
struct Seat {
    /// The posted packet the back prepares now (its half), 0 otherwise.
    std::uint64_t preparing{};
    /// The last packet the render thread retired, as this thread reads it.
    std::uint64_t played{};
    /// The last packet whose outputs this thread takes or removes: the render thread's PlayingPosition, played otherwise.
    std::uint64_t position{};
    /// The render thread or the fence thread: it acts at `position` (rule 2). Otherwise a back or core thread, after every
    /// pending addition.
    bool in_order{};
};

/// The rasterizer's reading of the calling thread's seat (`context`: its render channel), called under the buffer cache's
/// lock by every thread that adds to, subtracts from or commits a lot.
using SeatProbe = Seat (*)(const void* context) noexcept;

/// Rule 3: the position of the render thread playing packet `playing` (0: between packets, or a lent body), `done` when the
/// packet's commands are recorded.
[[nodiscard]] constexpr std::uint64_t PlayingPosition(std::uint64_t playing, bool done, std::uint64_t played) noexcept {
    if (playing == 0) {
        return played;
    }
    return done ? playing : playing - 1;
}

/// Rule 1: whether an addition goes to a pending lot.
[[nodiscard]] constexpr bool GoesPending(Mode mode, const Seat& seat) noexcept {
    return mode == Mode::Positional && seat.preparing != 0;
}

/// Rule 2: the last packet whose pending lot a subtraction takes from.
[[nodiscard]] constexpr std::uint64_t SubtractReach(const Seat& seat) noexcept {
    return seat.in_order ? seat.position : kEverything;
}

/// What an addition did.
struct AddOutcome {
    bool added{};          ///< false: the slot belongs to a packet not played (the caller adds to the cache's lot, counted)
    std::uint32_t folded{}; ///< the pending lots folded first
};

/// The pending lots, one per slot of the render thread's packet ring (packet n in slot (n - 1) % Slots).
template <std::size_t Slots = kSlots>
class Ring {
    static_assert(Slots > 0, "at least one slot");
    static constexpr std::size_t kWords = (Slots + 63) / 64;

public:
    using Set = Common::RangeSet<DAddr>;

    /// Rule 1 with SB2-B1: folds every lot of a packet up to `played` into `cache_of(kind)`, then adds [addr, addr + size)
    /// to the `kind` lot of packet `number`.
    template <class CacheOf>
    AddOutcome Add(Kind kind, std::uint64_t number, std::uint64_t played, DAddr addr, u64 size, CacheOf&& cache_of) {
        AddOutcome outcome;
        outcome.folded = FoldUpTo(played, cache_of);
        if (number == 0) {
            return outcome;
        }
        const std::size_t index = static_cast<std::size_t>((number - 1) % Slots);
        const std::size_t word = index >> 6;
        const std::uint64_t bit = std::uint64_t{1} << (index & 63);
        Slot& slot = slots[index];
        if ((occupied[word] & bit) != 0) {
            if (slot.number != number) {
                return outcome;
            }
        } else {
            occupied[word] |= bit;
            ++occupied_count;
            slot.number = number;
        }
        if (size != 0) {
            slot.sets[static_cast<std::size_t>(kind)].Add(addr, size);
        }
        outcome.added = true;
        return outcome;
    }

    /// The back before an addition (rule 1, SB2-B1) and the committer (rule 3): every lot of a packet up to `position` goes
    /// into the cache's lots. Returns the lots folded that held something.
    template <class CacheOf>
    std::uint32_t FoldUpTo(std::uint64_t position, CacheOf&& cache_of) {
        if (occupied_count == 0) {
            return 0;
        }
        std::uint32_t folded = 0;
        for (std::size_t w = 0; w < kWords; ++w) {
            for (std::uint64_t mask = occupied[w]; mask != 0; mask &= mask - 1) {
                const std::size_t bit_idx = static_cast<std::size_t>(std::countr_zero(mask));
                const std::size_t index = (w << 6) | bit_idx;
                Slot& slot = slots[index];
                if (slot.number > position) {
                    continue;
                }
                bool held = false;
                for (std::size_t kind = 0; kind < kKinds; ++kind) {
                    Set& set = slot.sets[kind];
                    if (set.Empty()) {
                        continue;
                    }
                    held = true;
                    Set& cache = cache_of(static_cast<Kind>(kind));
                    set.ForEach([&cache](DAddr lower, DAddr upper) { cache.Add(lower, upper - lower); });
                    set.Clear();
                }
                folded += held ? 1 : 0;
                slot.number = 0;
                occupied[w] &= ~(std::uint64_t{1} << bit_idx);
                --occupied_count;
            }
        }
        return folded;
    }

    /// Rule 2: [addr, addr + size) leaves the `kind` lot of every pending packet up to `reach` (SubtractReach).
    void Subtract(Kind kind, DAddr addr, u64 size, std::uint64_t reach) {
        if (size == 0 || occupied_count == 0) {
            return;
        }
        for (std::size_t w = 0; w < kWords; ++w) {
            for (std::uint64_t mask = occupied[w]; mask != 0; mask &= mask - 1) {
                const std::size_t index = (w << 6) | static_cast<std::size_t>(std::countr_zero(mask));
                Slot& slot = slots[index];
                if (slot.number <= reach) {
                    slot.sets[static_cast<std::size_t>(kind)].Subtract(addr, size);
                }
            }
        }
    }

    /// The parts of [addr, addr + size) in a lot of either kind of a packet after `after`: GPU writes a copy recorded at
    /// position `after` does not take (SB2-B2 for the positional path). Pieces of different lots may overlap.
    template <class Func>
    void ForEachPendingAfter(std::uint64_t after, DAddr addr, u64 size, Func&& func) const {
        if (size == 0 || occupied_count == 0) {
            return;
        }
        for (std::size_t w = 0; w < kWords; ++w) {
            for (std::uint64_t mask = occupied[w]; mask != 0; mask &= mask - 1) {
                const std::size_t index = (w << 6) | static_cast<std::size_t>(std::countr_zero(mask));
                const Slot& slot = slots[index];
                if (slot.number <= after) {
                    continue;
                }
                for (const Set& set : slot.sets) {
                    set.ForEachInRange(addr, size, func);
                }
            }
        }
    }

    /// Whether a pending lot of `kind` holds something (a fence or an early copy has work).
    [[nodiscard]] bool HasPending(Kind kind) const {
        if (occupied_count == 0) {
            return false;
        }
        for (std::size_t w = 0; w < kWords; ++w) {
            for (std::uint64_t mask = occupied[w]; mask != 0; mask &= mask - 1) {
                const std::size_t index = (w << 6) | static_cast<std::size_t>(std::countr_zero(mask));
                if (!slots[index].sets[static_cast<std::size_t>(kind)].Empty()) {
                    return true;
                }
            }
        }
        return false;
    }

    /// docs/critical-path-study.md 10.178 FN2-D1: whether a pending lot of `kind` of a packet up to `position` holds something
    /// (the render thread playing a posted fence asks it at its position: lots of later packets are not this fence's).
    [[nodiscard]] bool HasPendingUpTo(Kind kind, std::uint64_t position) const {
        if (occupied_count == 0) {
            return false;
        }
        for (std::size_t w = 0; w < kWords; ++w) {
            for (std::uint64_t mask = occupied[w]; mask != 0; mask &= mask - 1) {
                const std::size_t index = (w << 6) | static_cast<std::size_t>(std::countr_zero(mask));
                const Slot& slot = slots[index];
                if (slot.number <= position && !slot.sets[static_cast<std::size_t>(kind)].Empty()) {
                    return true;
                }
            }
        }
        return false;
    }

    /// The lots that hold something of packets up to `position` (after a commit at a position at least the packets played:
    /// must be 0).
    [[nodiscard]] std::uint32_t HeldUpTo(std::uint64_t position) const {
        if (occupied_count == 0) {
            return 0;
        }
        std::uint32_t held = 0;
        for (std::size_t w = 0; w < kWords; ++w) {
            for (std::uint64_t mask = occupied[w]; mask != 0; mask &= mask - 1) {
                const std::size_t index = (w << 6) | static_cast<std::size_t>(std::countr_zero(mask));
                const Slot& slot = slots[index];
                if (slot.number <= position && (!slot.sets[0].Empty() || !slot.sets[1].Empty())) {
                    ++held;
                }
            }
        }
        return held;
    }

    /// Whether no slot is taken.
    [[nodiscard]] bool Empty() const {
        return occupied_count == 0;
    }

private:
    struct Slot {
        std::uint64_t number{};
        std::array<Set, kKinds> sets;
    };
    std::array<Slot, Slots> slots;
    std::array<std::uint64_t, kWords> occupied{};
    std::uint32_t occupied_count{};
};

} // namespace VideoCommon::DownloadLots

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

namespace VideoCommon::Samples {
inline constexpr std::size_t MaxSlices = 256;
// Packet ring slots. A packet holds one until it is cpu_done, gpu_done and published. A forced drain
// happens only with the ring full, so this is also how many reports fit between two fence waits
// (inventory 7.5.29). Everything sized by it (buffers, downloads, MaxBanks) follows; the Ledger keeps
// the occupied slots in one 64-bit mask.
inline constexpr std::size_t MaxPackets = 64;
static_assert(MaxPackets <= 64, "Ledger::used is a 64-bit mask");

struct Span {
    std::size_t bank;
    std::uint64_t generation;
    std::size_t first;
    std::size_t count;
    std::size_t offset;
};

// Immutable after Seal, except for the result and completion flags. CPU completion publishes the
// absolute value before IsFinalValueSynced; publication completion releases the ring slot last.
struct Packet {
    std::uint64_t epoch;
    std::uint64_t end;
    std::size_t buffer;
    std::size_t count;
    std::vector<Span> spans;
    std::optional<std::size_t> report;
    std::uint64_t absolute{};
    std::atomic<bool> cpu_done{};
    std::atomic<bool> gpu_done{};
    std::atomic<bool> published{};

    std::size_t ReportOffset() const { return 0; }

    bool Retirable() const {
        return cpu_done.load(std::memory_order_acquire) &&
               gpu_done.load(std::memory_order_acquire) && published.load(std::memory_order_acquire);
    }
};

// Producer-owned accounting, used directly by SamplesStreamer. No physical-bank sort, endpoint
// arithmetic, or mutable report prefix. The adapter owns query refs, Vulkan recording and fencing.
inline void ValidateGeneration(const Span& span, std::uint64_t generation) {
    if (span.generation != generation) throw std::logic_error("recycled sample bank generation");
}

class Ledger {
public:
    void Begin(std::size_t bank, std::uint64_t generation, std::size_t slot) {
        if (active || slices == MaxSlices || packets.size() == MaxPackets) {
            throw std::logic_error("sample slice reserved without pressure preparation");
        }
        active = true;
        if (!tail.empty() && tail.back().bank == bank && tail.back().generation == generation &&
            tail.back().first + tail.back().count == slot) {
            ++tail.back().count;
        } else {
            tail.push_back({bank, generation, slot, 1, slices});
        }
        ++slices;
        ++position;
    }

    void Pause() { active = false; }
    bool Active() const { return active; }
    std::size_t Slices() const { return slices; }
    std::size_t InFlight() const { return packets.size(); }
    const auto& Tail() const { return tail; }
    const auto& Packets() const { return packets; }

    std::shared_ptr<Packet> Seal(std::optional<std::size_t> report = {}) {
        Retire();
        if (active || packets.size() == MaxPackets) {
            throw std::logic_error("sample checkpoint active or packet budget exhausted");
        }
        // The lowest slot no in-flight packet owns. A slot is in the mask from here until Retire.
        const auto buffer = static_cast<std::size_t>(std::countr_one(used));
        if (buffer >= MaxPackets) throw std::logic_error("sample packet slot mask full with a free budget");
        used |= std::uint64_t{1} << buffer;
        auto packet = std::make_shared<Packet>();
        packet->epoch = epoch;
        packet->end = position;
        packet->buffer = buffer;
        packet->count = static_cast<std::size_t>(position - cursor);
        packet->spans = std::move(tail);
        packet->report = report;
        packets.push_back(packet);
        tail.clear();
        slices = 0;
        cursor = position;
        return packet;
    }

    // The adapter drops the unconsumed tail's refs first. Old sealed packets remain immutable.
    void Reset() {
        if (active) throw std::logic_error("sample reset with an active query");
        tail.clear();
        slices = 0;
        cursor = position;
        ++epoch;
    }

    void Retire() {
        while (!packets.empty() && packets.front()->Retirable()) {
            // The slot goes back only here, with all three completion conditions met.
            used &= ~(std::uint64_t{1} << packets.front()->buffer);
            packets.pop_front();
        }
    }
    std::uint64_t Cursor() const { return cursor; }

private:
    std::uint64_t epoch{1};
    std::uint64_t position{};
    std::uint64_t cursor{};
    std::size_t slices{};
    bool active{};
    std::vector<Span> tail;
    std::uint64_t used{}; // bit i: slot i belongs to a packet still in `packets`
    std::deque<std::shared_ptr<Packet>> packets;
};

// Fencing-owned, or synchronously used after submission on the three CPU-only drivers. Both uses
// are serialized by the adapter. Reports and tail checkpoints take exactly the same path.
class Totals {
public:
    template <typename Read>
    std::uint64_t Complete(const Packet& packet, Read&& read) {
        if (packet.epoch != epoch) {
            epoch = packet.epoch;
            total = 0;
        }
        for (const auto& span : packet.spans) {
            for (std::size_t i = 0; i < span.count; ++i) total += read(span, i);
        }
        return total;
    }
private:
    std::uint64_t epoch{};
    std::uint64_t total{};
};
} // namespace VideoCommon::Samples

namespace VideoCommon::Samples {
// Commit MUST enqueue Pop and the publication-completion operation and submit their GPU work
// before Wait. Shared with the progress harness; never called with a cache or fence lock held.
template <typename Commit, typename Wait>
void DrainPackets(Ledger& ledger, Commit&& commit, Wait&& wait) {
    ledger.Retire();
    if (!ledger.InFlight()) return;
    auto last = ledger.Packets().back();
    commit();
    wait(*last);
    ledger.Retire();
}

/// Whether a synchronization (a fence commit, the guest's wait for idle, the conditional consumer) has
/// sample work to do: only a report whose value has not been uploaded yet. The open tail is not work
/// for it. Counting the tail made every fence with the occlusion counter open run the whole
/// synchronization, and with it the seal below (inventory 7.5.23).
[[nodiscard]] inline bool SyncPending(const Ledger& ledger, bool reports_pending) {
    static_cast<void>(ledger);
    return reports_pending;
}

/// The samples' share of a synchronization: it ends the active slice and leaves the tail open.
/// Nothing consumes a packet without a report, and a packet sealed inside a fence commit is taken
/// by that same fence after it was already decided to be a stub: its completion then waits on query
/// results nobody submitted, and so does whoever waits for the fencing thread (inventory 7.5.19).
/// Only a report (WriteCounter) and pressure (Prepare, the bank block of PrepareCounter) seal.
/// `seal` is taken so that this rule is executed, and mutated, by the progress harness through the
/// same call the streamer makes; it must not be called here.
template <typename Pause, typename Seal>
void Presync(Ledger& ledger, Pause&& pause, [[maybe_unused]] Seal&& seal) {
    static_cast<void>(ledger);
    pause();
}

template <typename Pause, typename Checkpoint, typename Drain>
void Prepare(Ledger& ledger, Pause&& pause, Checkpoint&& checkpoint, Drain&& drain) {
    ledger.Retire();
    if (ledger.InFlight() == MaxPackets) drain();
    if (ledger.Slices() == MaxSlices) {
        pause();
        checkpoint();
        if (ledger.InFlight() == MaxPackets) drain();
    }
}
} // namespace VideoCommon::Samples

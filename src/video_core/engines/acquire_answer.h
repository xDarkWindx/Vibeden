// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

#include "video_core/front_wake.h"
#include "video_core/map_generation.h"

// docs/draw-path-plan.md 27 (C-3, relaxed; policy acquire_answer): how the split's front answers a native semaphore
// acquire without draining the back. Our port of the Lichii's rule (xLichx build-341 9c9a1dfa, engines/puller.cpp
// CheckWithoutDrain and CanResumeAcquire, gpu_split.cpp NoteSemaphoreWrite): only a greater-or-equal acquire, with the
// macros on the front, releases that land in memory as the back runs them and the GPU-written page bits fed; the word's
// page never written by the GPU through the buffer cache. Then the last release the front sent to the word decides while
// the back may not have run it: a known payload that meets the acquire meets it (the commands after the acquire run on
// the back after the release, in ring order); a known payload that falls short does not; an unknown one drains. With no
// release queued there, the value the back already published at the word (PublishedWords: a release that ran, of any
// producer) decides; with none, the acquire drains: the front never reads the word before a drain (C3-B1, draw-path-plan 30.1:
// the back's QMD releases and the guest CPU store it with plain copies, so a read racing them is a data race whatever
// the reader does). The reference reads memory there; we do not.
// Blind spot: a write the front did not note (a compute QMD release, a DMA semaphore, a 3D report, the guest CPU) while
// a noted short payload makes a busy poll of a suspended acquire wait: the 1 ms valve drains for it. Policy verify
// drains as before and counts where this answer would have differed (Compare).
// Pure: no engine, no Vulkan, no globals. The caller (Tegra::Engines::Puller, with VideoCommon::GpuSplit owning the
// notes) gathers the inputs and owns the counters.
namespace Tegra::Engines::AcquireAnswer {

/// The policy's modes, in the order of Core::Policy::AcquireAnswer.
enum class Mode : std::uint8_t { Drain = 0, Noted = 1, Verify = 2 };

/// GpuSemaphoreOperation::AcquireGequal and AcquireEqual (puller.h; checked there with static_asserts).
inline constexpr std::uint32_t OpAcquireEqual = 0x1;
inline constexpr std::uint32_t OpAcquireGequal = 0x4;
/// The acquires the front answers; mask and the rest drain as before (UnsupportedOp).
[[nodiscard]] constexpr bool OpSupported(std::uint32_t op) {
    return op == OpAcquireGequal || op == OpAcquireEqual;
}
/// Whether `observed` meets the acquire `op` of `target`.
[[nodiscard]] constexpr bool Meets(std::uint32_t op, std::uint32_t observed, std::uint32_t target) {
    return op == OpAcquireEqual ? observed == target : observed >= target;
}
/// The valve: a busy poll of a suspended acquire drains at most once per this many nanoseconds (the reference's 1 ms).
inline constexpr std::uint64_t ValveNanoseconds = 1'000'000;

/// What the notes say about one word, given the position the back has run up to.
enum class QueuedKind : std::uint8_t {
    None,    ///< nothing noted to the word is still queued: memory would decide, so the acquire drains
    Known,   ///< the last write noted to the word is queued and writes `payload`
    KnownAdd, ///< the last write noted is a QMD reduction (add): the word will hold `payload`, a value summed on what the
              ///< back had published (C3-E2: right only while the word's value does not drop, as PublishedWords)
    Unknown, ///< the last write noted to the word is queued and writes a value the front cannot tell
    Evicted, ///< the word's slot holds another word's queued note: a queued write to ours may hide under it
};
/// The translation a device address came from (C3-B2, draw-path-plan 30.1): the address space (the memory manager's id)
/// and its mapping generation (VideoCommon::MapGeneration), read before the page table was. A release queues its GPU
/// address and the back translates it again when it runs it, so a note of its device word holds only while that
/// generation has not moved.
struct Translation {
    std::uint64_t space{};
    std::uint64_t generation{};
};
struct Queued {
    QueuedKind kind{QueuedKind::None};
    std::uint32_t payload{};
    std::uint64_t position{}; ///< the ring position the back runs the write by (Known and Unknown)
    Translation translation{}; ///< the release's, at the note (Known and Unknown)
    std::uint8_t producer{0};  ///< who sent the write (a Producer; Puller = 0), for the statistics (C3-E3-D1)
};

/// C3-B2 (draw-path-plan 30.3): where the back publishes a puller release. A release the front noted is bound to the
/// device address the front translated it to when it noted it, so a remap between an acquire's answer and the back
/// running the release cannot send it to another page than the word that answered the acquire. That is also when the
/// one-thread emulator translates it (the puller processes the method); the split only deferred the translation.
/// A release no note names keeps the back's translation.
struct ReleaseTarget {
    std::uint64_t device{};
    bool bound{};
};
/// `at_device(device)` publishes at a device address and returns false when the backend cannot; `at_gpu()` publishes
/// through the back's own translation of the GPU address.
template <class AtDevice, class AtGpu>
void Publish(const ReleaseTarget& target, AtDevice&& at_device, AtGpu&& at_gpu) {
    if (target.bound && at_device(target.device)) {
        return;
    }
    at_gpu();
}

/// Who published a semaphore word (the back's producers), for the statistics and the published table.
enum class Producer : std::uint8_t { Puller, Qmd, QmdAdd, Report3D, Dma, Other, Count };
inline constexpr std::size_t ProducerCount = static_cast<std::size_t>(Producer::Count);

/// docs/draw-path-plan.md 27 (C-3, QMD feed): the semaphore words the BACK published, by 4-byte device word, with the
/// value it wrote and a ring position after the entry that wrote it. The back writes it at the moment a release lands
/// in guest memory (the query cache's payload writes, the compute QMD reduction), whoever sent it; the front reads it to
/// answer an acquire whose release already ran, without reading guest memory (C3-B1: the table is the only shared state,
/// and both sides use atomics on it). Keyed by the device address the back actually wrote, so a remap cannot make it
/// name another word (C3-B2). Direct-mapped: a slot holds the last word published there, and a lookup of another word
/// finds nothing.
/// What it cannot see: a write by the guest CPU or by a writer that does not publish (copies, inline uploads, the
/// buffer cache's downloads; the last are excluded by the GPU-written page test). With the monotone assumption a value
/// that met the acquire still does; verify counts where the drained word says otherwise ("wrong", "decreased").
///
/// Writers and readers (docs/draw-path-plan.md 32.149): two writers, the back thread and, with release_landing=fenced,
/// the fence thread; one lock-free reader, the front. With fenced, what lands on the fence thread (writer Fence) is every
/// fence-flagged report: the puller's semaphore release with the fence bit, a plain QMD release, the 3D report with the
/// fence bit, the DMA semaphore; the QMD release that adds and the reports without the fence bit land and publish on the
/// back as it runs them (writer Back), as with at-once. A queued note of a fenced kind still answers (MetByQueued: the
/// work after the acquire follows it in ring order), and its published value counts only once it landed. Each slot is a seqlock: a writer takes the slot (sequence odd) with
/// one compare-exchange, so two writers never interleave on a slot, and publishes key, value and meta between two
/// sequence steps; the reader takes a copy and keeps it only when the sequence did not move, so it never pairs the value
/// of one write with the meta of another. A reader that meets a write in progress retries a few times and then answers
/// "not found" (the front drains: safe); it never waits for a writer.
/// Order of the two writers on one word. Memory holds the value of the store that ran last in real time, but the table
/// only sees the order in which the Publish calls took the slot, and a thread's store and its Publish are not one step.
/// So: the same writer twice in a row is in program order and the table is right (the last Publish wins); the other
/// writer publishing the same word with another value is a handoff whose real order the table cannot know, so the slot
/// is invalidated ("not found": the front drains and reads memory) and stays so until the writer that wrote the word
/// last publishes it again. The same value from the other writer keeps the slot (the table is right whichever store was
/// last; the larger position is kept, since a position only says "at or after"). Forget is a write of an unknown value
/// and follows the same rule. Left open (both need a second race inside the window of one Publish, or a collision, and
/// the worst case is the old one: a value the monotone assumption tolerates, which verify counts): a word evicted from
/// its slot between two racing writes of it takes the history away; and after an invalidation the writer that wrote
/// last may publish while the other's store is still in flight.
class PublishedWords {
public:
    static constexpr std::size_t SlotBits = 12;
    static constexpr std::size_t Slots = std::size_t{1} << SlotBits;
    /// Positions are kept below this bit; the producer is above it.
    static constexpr unsigned ProducerShift = 59;
    /// Who writes: the back thread, or the fence thread of release_landing=fenced.
    enum class Writer : std::uint8_t { Back, Fence };

    struct Seen {
        bool found{};
        std::uint32_t value{};
        std::uint64_t position{}; ///< at or after the end of the entry that wrote it (a later write's, at worst)
        Producer producer{Producer::Other};
    };

    /// Writer: `value` landed at the word `device_address`, written by `producer` during the entry that ends before
    /// `position`. Unaligned addresses and the first word of the space are not kept (the key 0 means empty).
    void Publish(std::uint64_t device_address, std::uint32_t value, std::uint64_t position, Producer producer,
                 Writer writer = Writer::Back) {
        const std::uint64_t key = device_address >> 2;
        if ((device_address & 3) != 0 || key == 0 || key > 0xffffffffULL) {
            return;
        }
        Cell& cell = cells[Slot(key)];
        const std::uint32_t seq = Lock(cell);
        const std::uint64_t old_packed = cell.packed.load(std::memory_order_relaxed);
        const std::uint64_t old_meta = cell.meta.load(std::memory_order_relaxed);
        const std::uint64_t position_bits = position & PositionMask;
        std::uint64_t new_meta = position_bits | (std::uint64_t(producer) << ProducerShift) | WriterBit(writer);
        if ((old_packed >> 32) == key && WriterOf(old_meta) != writer) {
            // The other writer wrote this word last: the order of the two stores in memory is not known here.
            if ((old_meta & InvalidBit) == 0 && static_cast<std::uint32_t>(old_packed) == value) {
                new_meta = std::max(position_bits, old_meta & PositionMask) |
                           (std::uint64_t(producer) << ProducerShift) | WriterBit(writer);
            } else {
                new_meta |= InvalidBit;
            }
        }
        Unlock(cell, seq, (key << 32) | value, new_meta);
    }
    /// Writer: the word was written with a value the back does not publish (a report's timestamp): forget it.
    void Forget(std::uint64_t device_address, Writer writer = Writer::Back) {
        const std::uint64_t key = device_address >> 2;
        Cell& cell = cells[Slot(key)];
        const std::uint32_t seq = Lock(cell);
        const std::uint64_t old_packed = cell.packed.load(std::memory_order_relaxed);
        const std::uint64_t meta =
            (old_packed >> 32) == key ? InvalidBit | WriterBit(writer) : cell.meta.load(std::memory_order_relaxed);
        Unlock(cell, seq, old_packed, meta);
    }
    /// Front: what the writers last published at the aligned word `device_address`; not found when a write is in
    /// progress or the slot was invalidated (a race of the two writers, or a forgotten word).
    [[nodiscard]] Seen At(std::uint64_t device_address) const {
        const std::uint64_t key = device_address >> 2;
        if (key == 0) {
            return {};
        }
        const Cell& cell = cells[Slot(key)];
        for (int attempt = 0; attempt < 8; ++attempt) {
            const std::uint32_t before = cell.seq.load(std::memory_order_acquire);
            if ((before & 1) != 0) {
                continue;
            }
            // Acquire loads: the second look at the sequence cannot move above them.
            const std::uint64_t packed = cell.packed.load(std::memory_order_acquire);
            const std::uint64_t meta = cell.meta.load(std::memory_order_acquire);
            if (cell.seq.load(std::memory_order_relaxed) != before) {
                continue;
            }
            if ((packed >> 32) != key || (meta & InvalidBit) != 0) {
                return {};
            }
            const auto producer = static_cast<std::size_t>((meta >> ProducerShift) & 7);
            return {true, static_cast<std::uint32_t>(packed), meta & PositionMask,
                    producer < ProducerCount ? static_cast<Producer>(producer) : Producer::Other};
        }
        return {};
    }
    /// With the writers stopped (a new ring: positions begin again).
    void Reset() {
        for (Cell& cell : cells) {
            cell.packed.store(0, std::memory_order_relaxed);
            cell.meta.store(0, std::memory_order_relaxed);
            cell.seq.store(0, std::memory_order_relaxed);
        }
    }

private:
    static constexpr std::uint64_t PositionMask = (std::uint64_t{1} << ProducerShift) - 1;
    static constexpr std::uint64_t WriterFenceBit = std::uint64_t{1} << 62;
    static constexpr std::uint64_t InvalidBit = std::uint64_t{1} << 63;
    [[nodiscard]] static constexpr std::uint64_t WriterBit(Writer writer) {
        return writer == Writer::Fence ? WriterFenceBit : 0;
    }
    [[nodiscard]] static constexpr Writer WriterOf(std::uint64_t meta) {
        return (meta & WriterFenceBit) != 0 ? Writer::Fence : Writer::Back;
    }
    struct Cell {
        std::atomic<std::uint32_t> seq{};    ///< even: stable; odd: a writer holds the cell
        std::atomic<std::uint64_t> packed{}; ///< key (device word) << 32 | value; 0: empty
        std::atomic<std::uint64_t> meta{};   ///< position | producer << ProducerShift | writer << 62 | invalid << 63
    };
    /// Takes the cell (writers serialize here; uncontended it is one compare-exchange). Returns the even sequence.
    [[nodiscard]] static std::uint32_t Lock(Cell& cell) {
        std::uint32_t seq = cell.seq.load(std::memory_order_relaxed);
        for (;;) {
            if ((seq & 1) == 0 &&
                cell.seq.compare_exchange_weak(seq, seq + 1, std::memory_order_acquire, std::memory_order_relaxed)) {
                return seq;
            }
            if ((seq & 1) != 0) {
                seq = cell.seq.load(std::memory_order_relaxed); // the holder is inside a few stores: spin
            }
        }
    }
    /// Stores under the cell and releases it. The data stores are release so a reader's acquire load of them also
    /// sees the odd sequence (or a later one) when it looks again.
    static void Unlock(Cell& cell, std::uint32_t seq, std::uint64_t packed, std::uint64_t meta) {
        cell.packed.store(packed, std::memory_order_release);
        cell.meta.store(meta, std::memory_order_release);
        cell.seq.store(seq + 2, std::memory_order_release);
    }
    [[nodiscard]] static std::size_t Slot(std::uint64_t key) {
        return static_cast<std::size_t>((key ^ (key >> SlotBits)) & (Slots - 1));
    }
    std::array<Cell, Slots> cells{};
};

/// C3-E3 (draw-path-plan 32.28): what a write of the 3D engine's `report_semaphore.query` does to the word at its address,
/// from the raw register alone (Maxwell3D::ProcessQueryGet decodes the same fields): operation in bits 0..1 (0 release, 1
/// acquire, 2 report only, 3 trap), report in bits 23..27 (0: the payload), short_query in bit 28 (4 bytes; else 16).
enum class ReportNoteKind : std::uint8_t {
    None,         ///< acquire and trap: nothing is written
    KnownRelease, ///< a release of the payload: the front knows what lands
    UnknownWrite, ///< another report, or a report-only write: bytes land whose value the front cannot tell
};
struct ReportNote {
    ReportNoteKind kind{ReportNoteKind::None};
    std::uint32_t bytes{};
};
[[nodiscard]] constexpr ReportNote ClassifyReportQuery(std::uint32_t raw) {
    const std::uint32_t operation = raw & 3;
    const std::uint32_t report = (raw >> 23) & 0x1f;
    const std::uint32_t bytes = ((raw >> 28) & 1) != 0 ? 4 : 16;
    if (operation == 0) {
        return {report == 0 ? ReportNoteKind::KnownRelease : ReportNoteKind::UnknownWrite, bytes};
    }
    if (operation == 2) {
        return {ReportNoteKind::UnknownWrite, bytes};
    }
    return {};
}

/// The releases the front sent, by 4-byte device word: the last one of each word, in a direct-mapped table (no
/// allocation, one cell per slot). Front thread only: written when a release is sent, read when an acquire is decided.
/// Why an evicted note is never missed: notes come in the order of their positions, which only grow, and a note
/// replaces its slot's cell; so every note a cell ever held has a position at or below the cell's. If the cell's
/// position is at or below `consumed`, every note it replaced ran too; if it is above and of another word, ours may be
/// queued: Evicted. A stale (lower) `consumed` only turns None into Known, Unknown or Evicted, never the reverse.
class ReleaseNotes {
public:
    static constexpr std::size_t SlotBits = 12;
    static constexpr std::size_t Slots = std::size_t{1} << SlotBits;

    /// A write of `payload` to the word at `device_address`, sent at `position` (the ring position after its entry).
    /// `known` false: a value the front cannot tell. An unaligned address writes part of two words, neither of which
    /// then holds a value the front names: both are noted unknown.
    /// `translation`: where `device_address` came from.
    void Note(std::uint64_t device_address, std::uint32_t payload, bool known, std::uint64_t position,
              Translation translation, Producer producer = Producer::Puller) {
        if ((device_address & 3) != 0) {
            const std::uint64_t word = device_address & ~std::uint64_t{3};
            NoteWord(word, 0, false, position, translation, producer);
            NoteWord(word + 4, 0, false, position, translation, producer);
            return;
        }
        NoteWord(device_address, payload, known, position, translation, producer);
    }
    /// A write of `bytes` bytes (4 or 16) to the words from `device_address` whose values the front cannot tell (a 3D report
    /// that is not a payload, a report-only write): each word is noted unknown at `position`, which drops a Known note
    /// older than it. An unaligned address writes part of two words (Note handles it).
    void NoteUnknown(std::uint64_t device_address, std::uint64_t bytes, std::uint64_t position, Translation translation,
                     Producer producer = Producer::Report3D) {
        for (std::uint64_t offset = 0; offset < bytes; offset += 4) {
            Note(device_address + offset, 0, false, position, translation, producer);
        }
    }
    /// A puller semaphore release of `bytes` bytes (4: the payload alone; 16: the payload as 64 bits, then a timestamp
    /// the front cannot tell; query_cache.h FinishCounterReport and the early payload write).
    void NoteRelease(std::uint64_t device_address, std::uint32_t payload, std::uint64_t bytes, std::uint64_t position,
                     Translation translation, Producer producer = Producer::Puller) {
        Note(device_address, payload, true, position, translation, producer);
        if (bytes > 4) {
            Note(device_address + 4, 0, true, position, translation, producer);
            for (std::uint64_t offset = 8; offset < bytes; offset += 4) {
                Note(device_address + offset, 0, false, position, translation, producer);
            }
        }
    }
    /// A QMD reduction of `delta` into the word at `device_address` was sent at `position` (C3-E2). `consumed` and
    /// `published` (what the back published at the word, PublishedWords::At) are read by the caller now.
    ///  - A queued Known or KnownAdd note of this word, from this translation, takes the delta (the kind stays: a store
    ///    plus an add is exact; an add on an add is as exact as its base), unless the sum overflows u32.
    ///  - Nothing queued at the word and a published value: KnownAdd of published + delta (the monotone assumption of
    ///    PublishedWords: no write the front cannot see lowered the word since).
    ///  - Anything else (unaligned, a colliding note, an unknown one, an overflow, nothing published): Unknown, so an
    ///    acquire drains and reads the word rather than a stale published value.
    void NoteAdd(std::uint64_t device_address, std::uint32_t delta, std::uint64_t position, Translation translation,
                 std::uint64_t consumed, const PublishedWords::Seen& published) {
        constexpr std::uint32_t Max = 0xffffffffU;
        if ((device_address & 3) == 0) {
            const std::uint64_t key = device_address >> 2;
            Cell& cell = cells[Slot(key)];
            const bool queued = cell.kind != QueuedKind::None && cell.position > consumed;
            if (queued) {
                if (cell.key == key && cell.translation.space == translation.space &&
                    cell.translation.generation == translation.generation &&
                    (cell.kind == QueuedKind::Known || cell.kind == QueuedKind::KnownAdd) && cell.payload <= Max - delta) {
                    // SL-4: a blind write queued after the base may have raised the word: the sum is a lower bound.
                    if (BlindAfter(cell.position, consumed)) [[unlikely]] {
                        cell.kind = QueuedKind::KnownAdd;
                        cell.producer = static_cast<std::uint8_t>(Producer::QmdAdd);
                    }
                    cell.payload += delta;
                    cell.position = position;
                    return;
                }
            } else if (published.found && published.value <= Max - delta) {
                cell = {key, position, translation, published.value + delta, QueuedKind::KnownAdd,
                        static_cast<std::uint8_t>(Producer::QmdAdd)};
                return;
            }
        }
        Note(device_address, 0, false, position, translation);
    }
    /// What the notes say about the aligned word at `device_address`, the back having run everything below `consumed`.
    [[nodiscard]] Queued At(std::uint64_t device_address, std::uint64_t consumed) const {
        const std::uint64_t key = device_address >> 2;
        const Cell& cell = cells[Slot(key)];
        if (cell.kind == QueuedKind::None || cell.position <= consumed) {
            return {};
        }
        if (cell.key != key) {
            return {QueuedKind::Evicted, 0, cell.position, {}};
        }
        // SL-4: a blind write queued after a known payload may change the word: what the payload says holds only as a
        // lower bound (the monotone assumption of KnownAdd), so an equal acquire drains.
        if (cell.kind == QueuedKind::Known && BlindAfter(cell.position, consumed)) [[unlikely]] {
            return {QueuedKind::KnownAdd, cell.payload, cell.position, cell.translation, cell.producer};
        }
        return {cell.kind, cell.payload, cell.position, cell.translation, cell.producer};
    }
    /// SL-4 (front_release_notes=all, docs/critical-path-study.md 8.6): a release to words the front cannot name was sent
    /// at `position` (a PCAS signal whose QMD the front could not read as the back will, a copy semaphore whose address
    /// it does not know). Until the back ran it, a Known note older than it reads as KnownAdd (At, NoteAdd). Words with
    /// no note keep what the back published decide, as for every unnoted write (the blind spot above).
    void NoteBlind(std::uint64_t position) {
        blind = (std::max)(blind, position);
    }
    /// Whether a blind write sent after `position` may still be queued, the back having run everything below `consumed`.
    [[nodiscard]] bool BlindAfter(std::uint64_t position, std::uint64_t consumed) const {
        return blind > consumed && position < blind;
    }
    /// A new ring (the split restarted): positions begin again, so nothing noted before means anything.
    void Reset() {
        cells.fill(Cell{});
        blind = 0;
    }

private:
    struct Cell {
        std::uint64_t key{};
        std::uint64_t position{};
        Translation translation{};
        std::uint32_t payload{};
        QueuedKind kind{QueuedKind::None}; ///< None (empty), Known, KnownAdd or Unknown
        std::uint8_t producer{0};          ///< a Producer
    };
    [[nodiscard]] static std::size_t Slot(std::uint64_t key) {
        // Semaphores are packed in a few pages: the low bits spread them; the fold keeps far words from aliasing.
        return static_cast<std::size_t>((key ^ (key >> SlotBits)) & (Slots - 1));
    }
    void NoteWord(std::uint64_t address, std::uint32_t payload, bool known, std::uint64_t position,
                  Translation translation, Producer producer) {
        const std::uint64_t key = address >> 2;
        cells[Slot(key)] = {key, position, translation, payload, known ? QueuedKind::Known : QueuedKind::Unknown,
                            static_cast<std::uint8_t>(producer)};
    }
    std::array<Cell, Slots> cells{};
    std::uint64_t blind{}; ///< see NoteBlind (0: none)
};

/// The table of the session (the split's back writes it while the policy is not drain).
[[nodiscard]] inline PublishedWords& SessionPublishedWords() {
    static PublishedWords table;
    return table;
}
/// Set by the split's front at a start with the policy not drain (before the back thread starts), cleared after the
/// back thread stopped: whether the back publishes.
inline std::atomic<bool> publishing_enabled{};
/// The back thread: the ring position at the start of the entry it runs, and whether this thread is the back.
inline thread_local std::uint64_t back_entry_position{};
inline thread_local bool on_back_thread{};

/// What the back thread publishes while a producer's release call runs (PublishScope); empty elsewhere, so a write the
/// query cache makes on another thread (a deferred fence operation) is not published.
struct Publishing {
    bool active{};
    Producer producer{Producer::Other};
    std::uint64_t position{};
};
inline thread_local Publishing publishing{};

/// Around a producer's release call on the back: what lands during it is published under `producer`, at the position
/// after the current entry's start (the entry ends at or after it; the front's later list reads wait for it).
class PublishScope {
public:
    explicit PublishScope(Producer producer) : saved{publishing} {
        if (on_back_thread && publishing_enabled.load(std::memory_order_relaxed)) {
            publishing = {true, producer, back_entry_position + 1};
        }
    }
    ~PublishScope() {
        publishing = saved;
    }
    PublishScope(const PublishScope&) = delete;
    PublishScope& operator=(const PublishScope&) = delete;

private:
    Publishing saved;
};

/// Which writer of PublishedWords this thread is: the back thread, or (release_landing=fenced) the fence thread that
/// runs a release the back handed over.
[[nodiscard]] inline PublishedWords::Writer CurrentPublishWriter() {
    return on_back_thread ? PublishedWords::Writer::Back : PublishedWords::Writer::Fence;
}

/// Called where a write lands in guest memory (query cache, compute reduction): `value` at `device_address`.
inline void PublishLanded(std::uint64_t device_address, std::uint32_t value) {
    // SL-1, SL-3: wherever it lands (one load while off); the position is the one the publication would carry.
    VideoCommon::FrontWake::OnLanded(device_address, value,
                                     publishing.active ? publishing.position
                                                       : VideoCommon::FrontWake::SuspendedWords::UnknownPosition);
    if (publishing.active) [[unlikely]] {
        SessionPublishedWords().Publish(device_address, value, publishing.position, publishing.producer,
                                        CurrentPublishWriter());
    }
}
/// The same for a word written with a value the back does not publish.
inline void ForgetLanded(std::uint64_t device_address) {
    if (publishing.active) [[unlikely]] {
        SessionPublishedWords().Forget(device_address, CurrentPublishWriter());
    }
}

/// A query report landed at `device_address` (query_cache.h): `value` as one word, or (`long_report`) as two words
/// followed by a timestamp, which is not a semaphore value and is forgotten.
inline void PublishLandedReport(std::uint64_t device_address, std::uint64_t value, bool long_report) {
    VideoCommon::FrontWake::OnLanded(device_address, static_cast<std::uint32_t>(value), // SL-1, SL-3
                                     publishing.active ? publishing.position
                                                       : VideoCommon::FrontWake::SuspendedWords::UnknownPosition);
    if (!publishing.active) [[likely]] {
        return;
    }
    PublishedWords& table = SessionPublishedWords();
    const PublishedWords::Writer writer = CurrentPublishWriter();
    table.Publish(device_address, static_cast<std::uint32_t>(value), publishing.position, publishing.producer, writer);
    if (long_report) {
        table.Publish(device_address + 4, static_cast<std::uint32_t>(value >> 32), publishing.position,
                      publishing.producer, writer);
        table.Forget(device_address + 8, writer);
        table.Forget(device_address + 12, writer);
    }
}

enum class Answer : std::uint8_t {
    MetByPublished, ///< by the value the back already published at the word (a release that ran)
    MetByQueued, ///< by the last release sent to the word, which the back may not have run yet
    NotMet,      ///< the queued release's known payload, or the published value, falls short
    Drain,       ///< drain the back and read the word as before (`reason` says why)
};

/// Why the decision asks for the drain, the first that holds in this order. None: not a drain.
enum class Reason : std::uint8_t {
    None,
    UnsupportedOp,  ///< mask (and unknown) acquires are not answered
    NoFrontMacros,  ///< the split is off or runs the macros on the back (the reference's condition)
    ReleasesLate,   ///< delayed fence operations or ordered queries: a release lands after the back ran it
    ListsUnfed,     ///< gpu_written_lists is not cut: the page bits are not fed, a clean bit says nothing
    Untranslated,   ///< the word does not translate, is unaligned or does not read
    SyncpointShim,  ///< the word is in the native syncpoint shim (read from the syncpoint manager)
    PageGpuWritten, ///< the buffer cache may hold the word newer than memory
    QueuedUnknown,  ///< the last write sent to the word is queued and its value is unknown
    NoteEvicted,    ///< another word's queued note holds the word's slot
    NoQueuedRelease, ///< no release noted to the word is queued and the back published none: only memory could answer
    MappingMoved,    ///< the page table changed around the acquire's translation (C3-B3) or since the queued note (C3-B2)
    OtherSpace,      ///< the queued release was noted through another address space than the acquire's (C3-B2)
    Count,
};
inline constexpr std::size_t ReasonCount = static_cast<std::size_t>(Reason::Count);

struct Inputs {
    std::uint32_t op{};    ///< the acquire's GpuSemaphoreOperation, raw
    std::uint32_t value{}; ///< the semaphore sequence it waits for
    bool front_macros{};   ///< the split is active and runs the macros on the front
    bool releases_land_at_once{};
    bool lists_fed{};
    bool translated{}; ///< the word has a device address and is 4-byte aligned
    bool syncpoint_shim{};
    bool page_gpu_written{};
    Queued queued{};
    PublishedWords::Seen published{}; ///< what the back published at the word (PublishedWords::At)
    /// The acquire's own translation: its address space and the generation read before it translated its address.
    Translation translation{};
    /// C3-B3 (docs/draw-path-plan.md 30.9): the generation read again after the translation (and the shim test). Equal to
    /// translation.generation and stable: no change of the page table overlapped the lookup.
    std::uint64_t translation_after{1};
};

struct Decision {
    Answer answer{Answer::Drain};
    Reason reason{Reason::None};
    std::uint64_t release_position{}; ///< MetByQueued, MetByPublished: the position the back runs the release by
    Producer producer{Producer::Puller}; ///< MetByQueued, MetByPublished, and NotMet: who wrote what decided
    std::uint32_t value{};               ///< MetByPublished and NotMet by a published value: the value
    /// Drain only (PD2-E5-D1, draw-path-plan 32.23 [D]): who published the word last, for the statistics: a Producer, or
    /// ProducerCount for none known (nothing published, or the inputs that carry it were not read before the reason).
    std::uint8_t last_producer{static_cast<std::uint8_t>(ProducerCount)};
    /// NotMet of an equal acquire by a published value that already equals the target (C3-E3-D2, statistics): the word
    /// held what it asked for, but the front cannot trust it (the guest CPU resets equality words).
    bool published_equals_target{};
    /// SL-3: NotMet of an equal acquire by a published value (published_equals_target says whether it is the target):
    /// the position the back ran that release by. Read only with acquire_equal=latched.
    std::uint64_t published_position{};
};

/// The reason, among those that need neither the notes' payload nor the word, why the decision drains; None if none.
[[nodiscard]] constexpr Reason ReasonBeforeNotes(const Inputs& in) {
    if (!OpSupported(in.op)) {
        return Reason::UnsupportedOp;
    }
    if (!in.front_macros) {
        return Reason::NoFrontMacros;
    }
    if (!in.releases_land_at_once) {
        return Reason::ReleasesLate;
    }
    if (!in.lists_fed) {
        return Reason::ListsUnfed;
    }
    if (!in.translated) {
        return Reason::Untranslated;
    }
    if (in.syncpoint_shim) {
        return Reason::SyncpointShim;
    }
    if (in.page_gpu_written) {
        return Reason::PageGpuWritten;
    }
    return Reason::None;
}

/// Who sent the write a Known note stands for (Other for an out-of-range value).
[[nodiscard]] constexpr Producer QueuedProducer(const Queued& queued) {
    return queued.producer < ProducerCount ? static_cast<Producer>(queued.producer) : Producer::Other;
}

/// The answer, from the inputs and the notes alone: no guest memory is read for it.
[[nodiscard]] constexpr Decision Decide(const Inputs& in) {
    const std::uint8_t last = in.published.found ? static_cast<std::uint8_t>(in.published.producer)
                                                 : static_cast<std::uint8_t>(ProducerCount);
    const auto drain = [last](Reason reason) {
        return Decision{Answer::Drain, reason, 0, Producer::Other, 0, last};
    };
    if (const Reason before = ReasonBeforeNotes(in); before != Reason::None) {
        return drain(before);
    }
    // C3-B3: what decides below (a queued note or a published value) is found by the device address the acquire
    // translated; that address names the word only if no change of the page table was in progress or happened between
    // the generation read before the translation and the one read after it (a remap of A to B could otherwise answer
    // the acquire from A's release).
    if (!VideoCommon::MapGeneration::Stable(in.translation.generation) ||
        in.translation_after != in.translation.generation) {
        return drain(Reason::MappingMoved);
    }
    if (in.queued.kind == QueuedKind::Known || in.queued.kind == QueuedKind::KnownAdd ||
        in.queued.kind == QueuedKind::Unknown) {
        // C3-B2: the back translates the release's GPU address again when it runs it. The note names this word only if
        // the page table did not change since the note (the acquire's own translation is stable, C3-B3 above); with
        // another address space the two generations cannot be compared.
        if (in.queued.translation.space != in.translation.space) {
            return drain(Reason::OtherSpace);
        }
        if (in.queued.translation.generation != in.translation.generation) {
            return drain(Reason::MappingMoved);
        }
    }
    switch (in.queued.kind) {
    case QueuedKind::Known:
        if (Meets(in.op, in.queued.payload, in.value)) {
            return {Answer::MetByQueued, Reason::None, in.queued.position, QueuedProducer(in.queued), in.queued.payload};
        }
        // The word will hold the payload, which does not meet it; waiting without a drain never passes it early.
        return {Answer::NotMet, Reason::None, 0, QueuedProducer(in.queued), in.queued.payload};
    case QueuedKind::KnownAdd:
        // C3-E2: a sum on a published base holds only for a value that does not drop: an equal acquire (a CPU reset
        // is what it waits for) drains.
        if (in.op != OpAcquireGequal) {
            return drain(Reason::QueuedUnknown);
        }
        if (in.queued.payload >= in.value) {
            return {Answer::MetByQueued, Reason::None, in.queued.position, Producer::QmdAdd, in.queued.payload};
        }
        return {Answer::NotMet, Reason::None, 0, Producer::QmdAdd, in.queued.payload};
    case QueuedKind::Unknown:
        return drain(Reason::QueuedUnknown);
    case QueuedKind::Evicted:
        return drain(Reason::NoteEvicted);
    case QueuedKind::None:
        break;
    }
    // Nothing queued that the front noted: what the back already published decides (the release ran). A value that
    // meets the acquire still does by the monotone assumption; one that falls short waits like a short queued payload.
    if (in.published.found) {
        // C3-E1-B1 (draw-path-plan 32.22): a published value never answers an equal acquire. The monotone assumption
        // protects only gequal; the guest CPU, which the table does not see, is what resets an equality semaphore (the
        // word published 1, the CPU wrote 0, a new acquire == 1 would resume on the old 1). So it is not met: a fresh
        // acquire drains and reads the word, a poll waits for the valve.
        if (in.op == OpAcquireEqual) {
            Decision not_met{Answer::NotMet, Reason::None, 0, in.published.producer, in.published.value};
            not_met.published_equals_target = in.published.value == in.value;
            // SL-3 (acquire_equal=latched): the position the back ran the release by, for the fresh acquire it answers.
            not_met.published_position = in.published.position;
            return not_met;
        }
        if (in.published.value >= in.value) {
            return {Answer::MetByPublished, Reason::None, in.published.position, in.published.producer,
                    in.published.value};
        }
        return {Answer::NotMet, Reason::None, 0, in.published.producer, in.published.value};
    }
    return drain(Reason::NoQueuedRelease);
}

/// Whether a decision lets the acquire go on without the drain.
[[nodiscard]] constexpr bool Met(const Decision& decision) {
    return decision.answer == Answer::MetByQueued || decision.answer == Answer::MetByPublished;
}

/// Whether the fresh acquire goes on without the drain: a release still queued or one the back published meets it, and
/// only with noted (verify decides the same and drains anyway; drain decides nothing).
[[nodiscard]] constexpr bool PassesWithoutDrain(Mode mode, const Decision& decision) {
    return mode == Mode::Noted && Met(decision);
}

/// What a poll of a suspended acquire does with a decision.
enum class PollStep : std::uint8_t {
    Resume, ///< met: the channel goes on without a drain
    Wait,   ///< not met, the valve closed: poll again later without a drain
    Drain,  ///< drain and read as before
};
enum class DrainCause : std::uint8_t {
    None,
    Reason, ///< the decision drains (its Reason)
    Valve,  ///< not met, and the last drain of this suspension is 1 ms old
    Idle,   ///< not met on an idle turn: the front has nothing else to do, and the turn owes its fence step (V1.2)
};
struct Poll {
    PollStep step{PollStep::Drain};
    DrainCause cause{DrainCause::None};
};

/// The 1 ms valve of one suspended acquire (the reference's, b837e742c4): when it last drained.
class Valve {
public:
    void Drained(std::uint64_t now_ns) {
        last = now_ns;
        armed = true;
    }
    /// Whether a busy poll at `now_ns` may drain. Never drained, or a clock that went back (the unsigned difference
    /// wraps above the valve): open.
    [[nodiscard]] bool Open(std::uint64_t now_ns) const {
        return !armed || now_ns - last >= ValveNanoseconds;
    }
    [[nodiscard]] std::uint64_t Elapsed(std::uint64_t now_ns) const {
        return armed ? (now_ns - last) : ValveNanoseconds;
    }

private:
    std::uint64_t last{};
    bool armed{};
};

/// The met answer of one suspended acquire, held until the channel resumes. A suspended channel is looked at twice per
/// resume: the front loop asks whether it can resume (Scheduler::ResumePending), then the channel's own step asks again
/// (DmaPusher::Step, Puller::ResumeNativeAcquire). The first look may spend what made it met: the drain closes the 1 ms
/// valve, and the latch is taken (dark again). Looked at afresh, the second finds the valve closed and a decision that
/// cannot see the word (a published slot invalidated by the two writers, a landing not published, a latch already
/// taken) and waits; the next round repeats both, and the channel never resumes although the word meets it (the
/// [AcquireAlarm] with the word at the target, draw-path-plan 32.154). A met acquire stays met: the hardware goes on
/// once it saw the value, whatever the word holds afterwards. `keep` false: no memo (each look decides afresh).
class ResumeMemo {
public:
    /// The answer of a look: the held one, else `look()`, held when met and `keep`.
    template <class Look>
    [[nodiscard]] bool Check(bool keep, Look&& look) {
        if (met) {
            return true;
        }
        const bool answer = look();
        met = keep && answer;
        return answer;
    }
    /// A new suspension or the resume.
    void Clear() {
        met = false;
    }
    [[nodiscard]] bool Held() const {
        return met;
    }

private:
    bool met{};
};

/// `op`: the acquire's operation. Lote1-B1 (draw-path-plan 32.27, 32.28): a poll of an equal acquire never waits. A counter
/// that goes from N to N+1 while it waits for N would pass the target unseen (the word is only read after a drain), so
/// whatever is not met drains; only gequal, which a larger value still meets, waits for the valve.
[[nodiscard]] constexpr Poll OnPoll(std::uint32_t op, const Decision& decision, bool idle, bool valve_open) {
    if (decision.answer == Answer::MetByQueued || decision.answer == Answer::MetByPublished) {
        return {PollStep::Resume, DrainCause::None};
    }
    if (op == OpAcquireEqual) {
        return {PollStep::Drain, DrainCause::Reason};
    }
    // A poll with nothing noted or published at the word waits like an unmet one: what would release it (the guest CPU, a
    // writer that does not publish) is seen by the drain the valve or an idle turn makes. Any other drain reason drains.
    if (decision.answer == Answer::Drain && decision.reason != Reason::NoQueuedRelease) {
        return {PollStep::Drain, DrainCause::Reason};
    }
    if (idle) {
        return {PollStep::Drain, DrainCause::Idle};
    }
    if (valve_open) {
        return {PollStep::Drain, DrainCause::Valve};
    }
    return {PollStep::Wait, DrainCause::None};
}

/// SL-3 (docs/critical-path-study.md 8.6, acquire_equal=latched), a suspended equal acquire whose channel waits in the
/// latch table. The latch is lit by the write that lands with the target value (FrontWake::SuspendedWords::OnWrite: the
/// back or the fence thread), so a counter that goes on from N to N+1 is not missed by the poll that waited for N. A
/// write the latch does not see (the guest CPU) is found by the drain the 1 ms valve opens.
enum class EqualPollStep : std::uint8_t {
    Resume, ///< the latch is lit: the channel goes on without a drain
    Wait,   ///< dark, the valve closed: poll again later without a drain
    Drain,  ///< dark and the valve open: drain and read as before
};
[[nodiscard]] constexpr EqualPollStep OnEqualPoll(bool latch_lit, bool valve_open) {
    if (latch_lit) {
        return EqualPollStep::Resume;
    }
    return valve_open ? EqualPollStep::Drain : EqualPollStep::Wait;
}

/// SL-3, a fresh equal acquire: the decision is a candidate to be answered by the published word when the back published
/// exactly the target with no release queued to the word, the page not GPU-written and the mapping stable (Decide
/// reached its published branch). The caller then reads the word from guest memory and asks FreshEqualMemoryAgrees.
[[nodiscard]] constexpr bool FreshEqualCandidate(std::uint32_t op, const Decision& decision) {
    return op == OpAcquireEqual && decision.answer == Answer::NotMet && decision.published_equals_target;
}
/// The word read from guest memory (without a lock: a stale value only sends the acquire to the drain) equals the target.
[[nodiscard]] constexpr bool FreshEqualMemoryAgrees(std::uint32_t memory_word, std::uint32_t target) {
    return memory_word == target;
}

/// Verify: how the drained word disagrees with what noted would have answered.
enum class Disagreement : std::uint8_t {
    None,
    Late,      ///< noted would have waited (NotMet), the drained word meets the acquire: a wait until the valve
    Unlanded,  ///< noted would have passed by a queued release, the drained word does not meet it (an error)
    Wrong,     ///< noted would have passed by a published value, the drained word does not meet it (an error)
    Decreased, ///< passed by a published value and still met, but the word is below it: the monotone assumption broke
    Count,
};
inline constexpr std::size_t DisagreementCount = static_cast<std::size_t>(Disagreement::Count);

[[nodiscard]] constexpr Disagreement Compare(const Decision& decision, bool drained_ready, std::uint32_t drained_word) {
    switch (decision.answer) {
    case Answer::NotMet:
        return drained_ready ? Disagreement::Late : Disagreement::None;
    case Answer::MetByQueued:
        return drained_ready ? Disagreement::None : Disagreement::Unlanded;
    case Answer::MetByPublished:
        if (!drained_ready) {
            return Disagreement::Wrong;
        }
        return drained_word < decision.value ? Disagreement::Decreased : Disagreement::None;
    case Answer::Drain:
        break;
    }
    return Disagreement::None;
}

/// The counters of the "Acquire answer" line, written by the front with relaxed atomics while the statistics run and
/// taken by the report thread.
struct Counters {
    /// The policy's mode while the split runs with notes (GpuSplit sets it at a start, clears it at a stop); the line
    /// prints only while it is not Drain. Not taken by Take.
    std::atomic<std::uint8_t> mode{};
    struct Site {
        std::atomic<std::uint64_t> seen{};
        std::atomic<std::uint64_t> by_queued{};
        std::array<std::atomic<std::uint64_t>, ProducerCount> by_published{}; ///< by the producer of the value
        std::atomic<std::uint64_t> not_met{};
        /// C3-E3-D1: the NotMet ones by who wrote the note or the published value.
        std::array<std::atomic<std::uint64_t>, ProducerCount> not_met_producer{};
        /// C3-E3-D2: the NotMet ones of an equal acquire whose word was published equal to the target.
        std::atomic<std::uint64_t> not_met_equal_published{};
        std::array<std::atomic<std::uint64_t>, ReasonCount> drained{}; ///< by Reason; [None] unused
        /// PD2-E5-D1: the drained ones by the last producer known at the word, [ProducerCount]: none.
        std::array<std::atomic<std::uint64_t>, ProducerCount + 1> drained_producer{};
    };
    Site fresh;
    Site poll;
    /// Fresh acquires drained for NoQueuedRelease with a compute entry queued: the share a front prediction of QMD
    /// releases (not built here) could answer.
    std::atomic<std::uint64_t> unnoted_compute_queued{};
    std::atomic<std::uint64_t> poll_waits{};       ///< polls that waited without a drain
    std::atomic<std::uint64_t> poll_valve{};       ///< polls drained by the valve
    std::atomic<std::uint64_t> poll_idle{};        ///< polls drained on an idle turn
    /// The same three for the equal acquires alone (C3-E1-D1): the gequal ones are the totals above minus these.
    std::atomic<std::uint64_t> poll_equal_waits{};
    std::atomic<std::uint64_t> poll_equal_valve{};
    std::atomic<std::uint64_t> poll_equal_idle{};
    std::array<std::atomic<std::uint64_t>, DisagreementCount> disagreements{}; ///< [None] unused
};

struct Totals {
    struct Site {
        std::uint64_t seen{};
        std::uint64_t by_queued{};
        std::array<std::uint64_t, ProducerCount> by_published{};
        std::uint64_t not_met{};
        std::array<std::uint64_t, ProducerCount> not_met_producer{};
        std::uint64_t not_met_equal_published{};
        std::array<std::uint64_t, ReasonCount> drained{};
        std::array<std::uint64_t, ProducerCount + 1> drained_producer{};
    };
    Site fresh;
    Site poll;
    std::uint64_t unnoted_compute_queued{};
    std::uint64_t poll_waits{};
    std::uint64_t poll_valve{};
    std::uint64_t poll_idle{};
    std::uint64_t poll_equal_waits{};
    std::uint64_t poll_equal_valve{};
    std::uint64_t poll_equal_idle{};
    std::array<std::uint64_t, DisagreementCount> disagreements{};
};

inline void Add(std::atomic<std::uint64_t>& counter) {
    counter.fetch_add(1, std::memory_order_relaxed);
}

/// SL-4 (statistics, the "Front release notes (SL-4)" line): the acquires, fresh and polled, met by a queued release, by
/// the producer of its note. Taken by the report thread.
inline std::array<std::atomic<std::uint64_t>, ProducerCount> met_by_queued_producer{};

/// One decision at a site (a fresh acquire, or a poll of a suspended one).
inline void CountDecision(Counters::Site& site, const Decision& decision) {
    Add(site.seen);
    switch (decision.answer) {
    case Answer::MetByQueued:
        Add(site.by_queued);
        Add(met_by_queued_producer[static_cast<std::size_t>(decision.producer) < ProducerCount
                                       ? static_cast<std::size_t>(decision.producer)
                                       : ProducerCount - 1]);
        break;
    case Answer::MetByPublished:
        Add(site.by_published[static_cast<std::size_t>(decision.producer)]);
        break;
    case Answer::NotMet:
        Add(site.not_met);
        Add(site.not_met_producer[static_cast<std::size_t>(decision.producer) < ProducerCount
                                      ? static_cast<std::size_t>(decision.producer)
                                      : ProducerCount - 1]);
        if (decision.published_equals_target) {
            Add(site.not_met_equal_published);
        }
        break;
    case Answer::Drain:
        Add(site.drained[static_cast<std::size_t>(decision.reason)]);
        Add(site.drained_producer[decision.last_producer <= ProducerCount ? decision.last_producer : ProducerCount]);
        break;
    }
}

[[nodiscard]] inline Totals Take(Counters& counters) {
    const auto take = [](std::atomic<std::uint64_t>& counter) { return counter.exchange(0, std::memory_order_relaxed); };
    const auto take_site = [&](Counters::Site& site) {
        Totals::Site out;
        out.seen = take(site.seen);
        out.by_queued = take(site.by_queued);
        for (std::size_t producer = 0; producer < ProducerCount; ++producer) {
            out.by_published[producer] = take(site.by_published[producer]);
        }
        out.not_met = take(site.not_met);
        for (std::size_t producer = 0; producer < ProducerCount; ++producer) {
            out.not_met_producer[producer] = take(site.not_met_producer[producer]);
        }
        out.not_met_equal_published = take(site.not_met_equal_published);
        for (std::size_t reason = 0; reason < ReasonCount; ++reason) {
            out.drained[reason] = take(site.drained[reason]);
        }
        for (std::size_t producer = 0; producer <= ProducerCount; ++producer) {
            out.drained_producer[producer] = take(site.drained_producer[producer]);
        }
        return out;
    };
    Totals totals;
    totals.fresh = take_site(counters.fresh);
    totals.poll = take_site(counters.poll);
    totals.unnoted_compute_queued = take(counters.unnoted_compute_queued);
    totals.poll_waits = take(counters.poll_waits);
    totals.poll_valve = take(counters.poll_valve);
    totals.poll_idle = take(counters.poll_idle);
    totals.poll_equal_waits = take(counters.poll_equal_waits);
    totals.poll_equal_valve = take(counters.poll_equal_valve);
    totals.poll_equal_idle = take(counters.poll_equal_idle);
    for (std::size_t kind = 0; kind < DisagreementCount; ++kind) {
        totals.disagreements[kind] = take(counters.disagreements[kind]);
    }
    return totals;
}

[[nodiscard]] constexpr const char* ModeName(Mode mode) {
    switch (mode) {
    case Mode::Noted:
        return "noted";
    case Mode::Verify:
        return "verify";
    case Mode::Drain:
        break;
    }
    return "drain";
}

/// The line (Split group, basic level). With drain nothing is decided and every count is 0.
[[nodiscard]] inline std::string Format(const Totals& t, double seconds, Mode mode) {
    // Rounded to the nearest unit per second; a non-positive window gives 0.
    const auto rate = [seconds](std::uint64_t value) {
        const double per_second = seconds > 0 ? static_cast<double>(value) / seconds : 0.0;
        return std::to_string(static_cast<std::uint64_t>(per_second + 0.5)) + "/s";
    };
    const auto reasons = [&](const Totals::Site& site) {
        const auto r = [&](Reason reason) { return rate(site.drained[static_cast<std::size_t>(reason)]); };
        return "unsupported op " + r(Reason::UnsupportedOp) + ", no front macros " + r(Reason::NoFrontMacros) +
               ", releases land late " + r(Reason::ReleasesLate) + ", page bits not fed " + r(Reason::ListsUnfed) +
               ", untranslated " + r(Reason::Untranslated) + ", syncpoint shim " + r(Reason::SyncpointShim) +
               ", page GPU-written " + r(Reason::PageGpuWritten) + ", queued unknown " + r(Reason::QueuedUnknown) +
               ", note evicted " + r(Reason::NoteEvicted) + ", no queued release " + r(Reason::NoQueuedRelease) +
               ", mapping moved " + r(Reason::MappingMoved) + ", other address space " + r(Reason::OtherSpace);
    };
    const auto published = [&](const Totals::Site& site) {
        const auto p = [&](Producer producer) { return rate(site.by_published[static_cast<std::size_t>(producer)]); };
        return "met by a published release: puller " + p(Producer::Puller) + ", QMD " + p(Producer::Qmd) +
               ", QMD add " + p(Producer::QmdAdd) + ", 3D report " + p(Producer::Report3D) + ", DMA " +
               p(Producer::Dma) + ", other " + p(Producer::Other);
    };
    const auto by_producer = [&](const Totals::Site& site) {
        const auto p = [&](std::size_t producer) { return rate(site.drained_producer[producer]); };
        return "puller " + p(0) + ", QMD " + p(1) + ", QMD add " + p(2) + ", 3D report " + p(3) + ", DMA " + p(4) +
               ", other " + p(5) + ", none " + p(ProducerCount);
    };
    const auto not_met_by = [&](const Totals::Site& site) {
        const auto p = [&](Producer producer) { return rate(site.not_met_producer[static_cast<std::size_t>(producer)]); };
        return "puller " + p(Producer::Puller) + ", QMD " + p(Producer::Qmd) + ", QMD add " + p(Producer::QmdAdd) +
               ", 3D report " + p(Producer::Report3D) + ", DMA " + p(Producer::Dma) + ", other " + p(Producer::Other);
    };
    const auto d = [&](Disagreement kind) { return t.disagreements[static_cast<std::size_t>(kind)]; };
    std::string line = "Acquire answer (C-3 relaxed, draw-path-plan 27): acquire_answer=";
    line += ModeName(mode);
    if (mode == Mode::Drain) {
        line += " (nothing decided)";
    } else if (mode == Mode::Verify) {
        line += " (what noted would do; every acquire still drains)";
    }
    line += "; fresh " + rate(t.fresh.seen) + ": met by a queued release " + rate(t.fresh.by_queued) + ", " +
            published(t.fresh) + ", not met (then drained) " + rate(t.fresh.not_met) + "; drained because " + reasons(t.fresh) +
            "; no queued release while compute was queued " + rate(t.unnoted_compute_queued);
    line += "; polls " + rate(t.poll.seen) + ": met by a queued release " + rate(t.poll.by_queued) + ", " +
            published(t.poll) + ", not met " +
            rate(t.poll.not_met) + " (waits without a drain " + rate(t.poll_waits) + ", valve drains " +
            rate(t.poll_valve) + ", idle-turn drains " + rate(t.poll_idle) + "; of them the equal acquires: waits " +
            rate(t.poll_equal_waits) + ", valve drains " + rate(t.poll_equal_valve) + ", idle-turn drains " +
            rate(t.poll_equal_idle) + "); drained because " + reasons(t.poll);
    line += "; not met by the producer of the note or published value: fresh " + not_met_by(t.fresh) + "; polls " +
            not_met_by(t.poll) + "; equal acquires not met with the target already published: fresh " +
            rate(t.fresh.not_met_equal_published) + ", polls " + rate(t.poll.not_met_equal_published);
    line += "; drained acquires by the last producer published at the word: fresh " + by_producer(t.fresh) +
            "; polls " + by_producer(t.poll);
    line += "; verify: late " + std::to_string(d(Disagreement::Late)) + ", unlanded (an error) " +
            std::to_string(d(Disagreement::Unlanded)) + ", wrong (an error) " + std::to_string(d(Disagreement::Wrong)) +
            ", decreased (the monotone assumption broke) " + std::to_string(d(Disagreement::Decreased)) +
            " in the window";
    return line;
}

} // namespace Tegra::Engines::AcquireAnswer

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/critical-path-study.md 10.29.1 and 10.31 (E2-1): the pure parts of the policy e2_draw_path, a declared performance
// experiment of the posted draw path (render_thread=on). No Vulkan, no engine type: the rasterizer instantiates the
// templates with Maxwell3D's types, src/tests/video_core/e2_draw_path.cpp (tools/frame-stats-harness) with models.

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "video_core/shader_build_stats.h"

namespace VideoCommon::E2DrawPath {

/// In the order of the policy's modes (core/policy_registry.h, kE2DrawPathModes).
enum class Mode : unsigned char { Off = 0, State = 1, SingleLock = 2 };

/// The per-draw state work of E2-1 (constant buffer dirty mask, topology-only draw state, page pointer for handle words).
[[nodiscard]] constexpr bool CompactState(Mode mode) noexcept {
    return mode == Mode::State || mode == Mode::SingleLock;
}

/// One buffer cache lock per posted draw instead of three.
[[nodiscard]] constexpr bool SingleBufferLock(Mode mode) noexcept {
    return mode == Mode::SingleLock;
}

/// The mode as the policy spells it, for the log and the statistics line.
[[nodiscard]] constexpr const char* Name(Mode mode) noexcept {
    switch (mode) {
    case Mode::Off:
        return "off";
    case Mode::State:
        return "e2-1-state";
    case Mode::SingleLock:
        return "e2-1";
    }
    return "off";
}

/// The constant buffer bindings written since the last packet, one bit per (stage, slot): set by the engine's one bind
/// funnel (Maxwell3D::ProcessCBBind, register and HLE macro binds alike) on the thread that runs the engine, read and
/// cleared by the same thread when it fills a packet. A bind outside [Stages x Slots] (a slot field wider than the
/// array) cannot be named by a bit: it is remembered as `outside`, and the next fill compares every binding.
template <std::size_t Stages, std::size_t Slots>
class CbufDirtyMask {
    static_assert(Slots <= 32, "one u32 per stage");

public:
    void Note(std::size_t stage, std::size_t slot) noexcept {
        if (stage < Stages && slot < Slots) {
            bits[stage] |= std::uint32_t{1} << slot;
        } else {
            outside = true;
        }
    }
    [[nodiscard]] bool Outside() const noexcept {
        return outside;
    }
    [[nodiscard]] std::uint32_t Bits(std::size_t stage) const noexcept {
        return bits[stage];
    }
    [[nodiscard]] bool Empty() const noexcept {
        for (const std::uint32_t stage_bits : bits) {
            if (stage_bits != 0) {
                return false;
            }
        }
        return !outside;
    }
    void Clear() noexcept {
        bits.fill(0);
        outside = false;
    }
    /// Calls `visit(stage, slot)` once per noted binding, stages in order and slots ascending (the order of a full
    /// compare), then clears the mask. Returns the number of visits. Not to be used while Outside(): the caller compares
    /// every binding then (and clears).
    template <class Visit>
    std::uint32_t TakeEach(Visit&& visit) {
        std::uint32_t visits = 0;
        for (std::size_t stage = 0; stage < Stages; ++stage) {
            std::uint32_t pending = bits[stage];
            while (pending != 0) {
                const auto slot = static_cast<std::size_t>(std::countr_zero(pending));
                pending &= pending - 1;
                visit(stage, slot);
                ++visits;
            }
        }
        Clear();
        return visits;
    }

private:
    std::array<std::uint32_t, Stages> bits{};
    bool outside{};
};

/// The packet's constant buffer delta from the mask: each noted binding whose (address, size, enabled) differs from what
/// the last packet sent goes into `changes` (as `make_change(stage, slot, info)`), and `sent` takes it. With every write
/// of a binding noted, this is the delta a compare of every binding gives, in the same order (the test pins it). Returns
/// the number of changes; `visits` gets the number of bindings compared.
template <class Mask, class Stages, class Changes, class MakeChange>
std::uint32_t DeltaFromMask(Mask& mask, const Stages& now, Stages& sent, Changes& changes, MakeChange&& make_change,
                            std::uint32_t& visits) {
    std::uint32_t count = 0;
    visits = mask.TakeEach([&](std::size_t stage, std::size_t slot) {
        const auto& info = now[stage].const_buffers[slot];
        auto& last = sent[stage].const_buffers[slot];
        if (info.address != last.address || info.size != last.size || info.enabled != last.enabled) {
            changes[count++] = make_change(stage, slot, info);
            last = info;
        }
    });
    return count;
}

/// The draw state a packet gives the render thread's view engine (critical-path-study.md 10.31 item 1). The render
/// thread reads one field of it for a posted draw: the topology (the dynamic topology, primitive restart and depth bias
/// enable, and the query cache's stream topology); a posted packet's draw parameters travel in the slot. `topology_only`
/// (e2_draw_path not off, a posted draw): only the topology goes; otherwise (off, a sync, a seed, any other packet) the
/// whole state, as before.
template <class Update, class DrawState>
void FillDrawState(Update& update, const DrawState& bound, bool topology_only) {
    update.draw_state_full = !topology_only;
    if (topology_only) {
        update.draw_topology = bound.topology;
    } else {
        update.draw_state = bound;
    }
}

/// The render thread's side (or E's, at a sync): the view engine's draw state from the packet.
template <class Update, class DrawState>
void ApplyDrawState(const Update& update, DrawState& view) {
    if (update.draw_state_full) {
        view = update.draw_state;
    } else {
        view.topology = update.draw_topology;
    }
}

/// The handle words of one capture (GraphicsPipeline::CaptureHandles) read through the host pointer of their page, the
/// pattern of ConfigureSplitImpl's read_handle_word, instead of a translation per word (critical-path-study.md 10.31
/// item 2: no memo across draws, every word is read from live memory). Lives for one capture: the pointer of a page is
/// looked up at its first word and dropped with the reader. A word that crosses the page end, a page without a pointer
/// and a page the memory refuses (`PagePointer` returns null: unmapped, or the syncpoint shim, whose words are not
/// memory) are read word by word, as before. `Memory`: `ReadWord(address)` (the word read of before),
/// `PagePointer(page)`, `NotePointerRead()` (the read statistics the word read keeps).
template <class Memory, std::uint64_t PageSize>
class PageWordReader {
    static_assert(std::has_single_bit(PageSize) && PageSize >= sizeof(std::uint32_t));

public:
    explicit PageWordReader(Memory& memory_) : memory{memory_} {}

    [[nodiscard]] std::uint32_t Read(std::uint64_t address) {
        constexpr std::uint64_t mask = PageSize - 1;
        if ((address & mask) > PageSize - sizeof(std::uint32_t)) {
            ++word_reads;
            return memory.ReadWord(address);
        }
        if (const std::uint64_t base = address & ~mask; base != page) {
            page = base;
            pointer = memory.PagePointer(base);
        }
        if (pointer == nullptr) {
            ++word_reads;
            return memory.ReadWord(address);
        }
        std::uint32_t word;
        std::memcpy(&word, pointer + (address & mask), sizeof(word));
        memory.NotePointerRead();
        ++pointer_reads;
        return word;
    }
    [[nodiscard]] std::uint64_t PointerReads() const noexcept {
        return pointer_reads;
    }
    [[nodiscard]] std::uint64_t WordReads() const noexcept {
        return word_reads;
    }

private:
    Memory& memory;
    std::uint64_t page{~std::uint64_t{0}};
    const std::uint8_t* pointer{};
    std::uint64_t pointer_reads{};
    std::uint64_t word_reads{};
};

/// The window counts of the "Render thread" line's e2_draw_path part (E, relaxed; taken by the statistics report).
struct Snapshot {
    std::uint64_t compact_packets{};  ///< posted draws whose packet carried only the topology of the draw state
    std::uint64_t mask_fills{};       ///< packets whose constant buffer bindings came from the dirty mask
    std::uint64_t mask_visits{};      ///< bindings those fills compared (one per noted binding)
    std::uint64_t mask_full{};        ///< fills that compared every binding: a bind outside the mask's range
    std::uint64_t pointer_reads{};    ///< handle words read through the page pointer
    std::uint64_t word_reads{};       ///< handle words read word by word (page end, no pointer, syncpoint shim)
    std::uint64_t single_locks{};     ///< posted draws prepared under one buffer cache lock
    std::uint64_t relocks{};          ///< of those, the lock released and taken again (descriptor room, storage scatter)
};

struct Counters {
    std::atomic<std::uint64_t> compact_packets{}, mask_fills{}, mask_visits{}, mask_full{}, pointer_reads{},
        word_reads{}, single_locks{}, relocks{};

    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {
        counter.fetch_add(value, std::memory_order_relaxed);
    }
    [[nodiscard]] Snapshot Take() noexcept {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Snapshot s;
        s.compact_packets = take(compact_packets);
        s.mask_fills = take(mask_fills);
        s.mask_visits = take(mask_visits);
        s.mask_full = take(mask_full);
        s.pointer_reads = take(pointer_reads);
        s.word_reads = take(word_reads);
        s.single_locks = take(single_locks);
        s.relocks = take(relocks);
        return s;
    }
};
/// The emulator's (one rasterizer).
inline Counters counters;

/// The e2_draw_path part of the "Render thread" line: empty with the policy off; with it on, always said (zeros
/// included), so a missing segment is never read as "nothing happened". `render_thread_on`: the policy acts only on the
/// posted path.
[[nodiscard]] inline std::string FormatLine(const Snapshot& c, double seconds, Mode mode, bool render_thread_on) {
    if (mode == Mode::Off) {
        return {};
    }
    std::string line = std::string{"; e2_draw_path="} + Name(mode);
    if (!render_thread_on) {
        return line + ": inactive (render_thread is not on)";
    }
    using ShaderBuildStats::Fixed;
    const auto per_second = [&](std::uint64_t value) {
        return Fixed(seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0, 0) + "/s";
    };
    line += ": topology-only packets " + per_second(c.compact_packets) + ", cbuf mask fills " +
            per_second(c.mask_fills) + " (bindings visited " + per_second(c.mask_visits) +
            ", full compares for a bind outside the mask " + per_second(c.mask_full) +
            "), handle words by page pointer " + per_second(c.pointer_reads) + ", by word " +
            per_second(c.word_reads);
    if (SingleBufferLock(mode)) {
        line += ", draws under one buffer lock " + per_second(c.single_locks) + " (relocked " +
                per_second(c.relocks) + ")";
    }
    return line;
}

} // namespace VideoCommon::E2DrawPath

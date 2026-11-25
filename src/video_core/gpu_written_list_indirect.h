// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <unordered_map>

// docs/critical-path-study.md 8.6, SL-5 (policy gpu_written_lists=indirect, an experiment off by default): command list
// entries whose words the GPU wrote, carried without reading them back. Under "cut" the front drains the split at such an
// entry, downloads its pages and composes it (video_core/gpu_written_list.h); here an entry of a kind this header knows
// is parsed with placeholders in place of its words, and the back takes the words over on the host GPU. Every other
// entry, and every other use of a carried word, falls back to the "cut" path, counted by reason.
//
// Pure: what the DmaPusher, the engines' fronts and the back decide, without them. The kinds follow the two references:
// - a compute macro call whose 1 to 3 parameters are the entry (xDarkWindx/xLichx 1d471c6, nx2_list_indirect.h: Ocarina
//   of Time's culling writes the grid of a later dispatch as the parameters of compute macro 0xe74);
// - a 3D macro call whose 2 parameters are the entry (xDarkWindx/xFritchx c36d853, nx2_list_draw.h: the culling writes
//   the vertex count and first vertex of a draw as the parameters of 3D macro 0xe62).
namespace VideoCommon::ListIndirect {

/// The kinds of carried entry, by the macro call the entry is all the parameters of.
enum class Kind : std::uint8_t {
    ComputeCall, ///< A compute macro call of 1 to 3 parameters
    DrawCall,    ///< A 3D macro call of 2 parameters
    Count,
};
inline constexpr std::array<std::string_view, static_cast<std::size_t>(Kind::Count)> kind_names{"compute", "draw"};

/// Why a GPU-written entry was read back as under "cut" (the counters of the report line; nothing falls back in silence).
enum class FallBack : std::uint8_t {
    NotCall,        ///< Not exactly all the parameters of one macro call, from its first (commands, other data)
    Resumed,        ///< Resumed after an acquire: no copy from the submission, its words may be new
    OtherEngine,    ///< A macro call of an engine of no carried kind, or a 3D call of another size
    KindNotCarried, ///< A kind this build classifies and does not carry yet
    FrontOff,       ///< The split's front does not run the engine's macros
    CallStarted,    ///< The macro call took parameters before this entry
    Placement,      ///< The words are not on one contiguous mapped device range now
    NoSlot,         ///< The renderer has no slots, or every slot is held
    Refused,        ///< The dry run of the call does not leave the words only where the back takes them over
    ShadowReplay,   ///< A 3D call under shadow RAM replay: the registers would take the shadow words, not the call's
    MacroOnBack,    ///< A 3D call while macro_on_back may own the registers the call writes
    BackOwned,      ///< list_draw_on_back: a back-run call owns a register the 3D call needs (OwnerRefusal says which)
    Count,
};
inline constexpr std::array<std::string_view, static_cast<std::size_t>(FallBack::Count)> fall_back_names{
    "not a whole call", "resumed",   "other engine", "kind not carried",       "front not running macros",
    "call started",     "placement", "no slot",      "refused by the dry run", "shadow RAM replay",
    "macro_on_back",    "back-owned register"};

/// list_draw_on_back (docs/draw-path-plan.md 32.180): which register a back-run call (macro_on_back) still owned when a
/// 3D draw call was refused (FallBack::BackOwned), first match in this order.
enum class OwnerRefusal : std::uint8_t {
    DrawParameter, ///< The vertex count or the first vertex (owner only)
    Read,          ///< A register the call's dry run reads
    Write,         ///< A register the call's dry run writes (owner only)
    Count,
};
inline constexpr std::array<std::string_view, static_cast<std::size_t>(OwnerRefusal::Count)> owner_refusal_names{
    "draw parameter", "read register", "written register"};

/// Why the front read carried words back after all (it concretized them: drained the split and read the slots), or why
/// the back did. Counted; the macro then runs on the words themselves, as under "cut".
enum class ReadBack : std::uint8_t {
    Escaped,   ///< A macro used a carried word otherwise than moving it (a branch, an address, any computation)
    Failed,    ///< The dry run of a macro failed: it runs the old way, and fails there as it did
    Sink,      ///< A carried word reached a register the back does not take it over from
    Upload,    ///< A carried word reached the data of an inline upload the back cannot land it in (not linear, or lines)
    MacroCode, ///< A macro that sees carried words loads or binds macro code
    Stop,      ///< The split stopped with carried words held
    Grid,      ///< The back met a QMD grid that is not one slot's three placeholders in order
    NotTaken,  ///< The call the front prepared for an entry did not take its placeholders (never expected)
    DrawRead,  ///< A 3D macro read a draw parameter that holds a carried word
    ShadowMode, ///< The 3D shadow RAM stops tracking with carried draw parameters held, or a carrying call sets its mode
    Count,
};
inline constexpr std::array<std::string_view, static_cast<std::size_t>(ReadBack::Count)> read_back_names{
    "escaped",       "dry run failed", "other register",          "inline upload",       "macro code",
    "split stopped", "mixed grid",     "prepared call not taken", "draw parameter read", "shadow RAM mode"};

/// The engine bound to the entry's subchannel, as far as the kinds go.
enum class Engine : std::uint8_t { None, Compute, Maxwell3D, Other };

/// What the DmaPusher knows of an entry before it reads it: its size, whether it resumes after an acquire, and the method
/// header it continues (dma_state: the method and the words it still takes; 0 when the entry starts with a header).
struct EntryShape {
    std::uint32_t size{};
    bool resumed{};
    std::uint32_t method{};
    std::uint32_t method_count{};
    Engine engine{Engine::None};
};

/// The first method of the macro registers (both engines).
inline constexpr std::uint32_t MacroRegistersStart = 0xe00;
/// The most words a carried entry has (a compute call: the grid, x, y and z).
inline constexpr std::uint32_t MaxCallWords = 3;
/// The words of a carried 3D call (vertex count and first vertex).
inline constexpr std::uint32_t DrawCallWords = 2;

/// The kind of an entry, or why it is none. A kind is a candidate only: the engine, the placement and the slots decide.
struct Classified {
    bool candidate{};
    Kind kind{Kind::Count};
    FallBack reason{FallBack::Count};
};

[[nodiscard]] constexpr Classified Classify(const EntryShape& shape) {
    if (shape.resumed) {
        return {false, Kind::Count, FallBack::Resumed};
    }
    // All the parameters of one call, from its first: its header ended the entry before (an even macro method starts a
    // call; the words after its first go to the odd one), and the entry holds every word the header still takes.
    if (shape.size == 0 || shape.method_count != shape.size || shape.method < MacroRegistersStart ||
        (shape.method & 1) != 0) {
        return {false, Kind::Count, FallBack::NotCall};
    }
    if (shape.engine == Engine::Compute && shape.size <= MaxCallWords) {
        return {true, Kind::ComputeCall, FallBack::Count};
    }
    if (shape.engine == Engine::Maxwell3D && shape.size == DrawCallWords) {
        return {true, Kind::DrawCall, FallBack::Count};
    }
    return {false, Kind::Count, FallBack::OtherEngine};
}

// The placeholders (port of xLichx 1d471c6 nx2_list_indirect.h, Placeholder to GridSlot, unchanged in value).

/// Slots the back keeps carried words in, and the words a slot holds.
inline constexpr std::uint32_t SlotCount = 4096;
inline constexpr std::uint32_t SlotWords = MaxCallWords;

/// The value the front carries for word `word` of the entry in `slot`. A real grid never has a width this large (over 4
/// billion groups). Word 0 is never 0 and the low 16 bits of words 1 and 2 never are, so the QMD scheduler's empty grid
/// check (native_qmd.h) never drops a dispatch whose grid is placeholders.
inline constexpr std::uint32_t PlaceholderMagic = 0xF1A90000U;
static_assert((SlotCount << 2) <= 0x10000);

[[nodiscard]] constexpr std::uint32_t Placeholder(std::uint32_t slot, std::uint32_t word) {
    return PlaceholderMagic | (slot << 2) | word;
}
[[nodiscard]] constexpr std::uint32_t PlaceholderSlot(std::uint32_t value) {
    return (value & 0xFFFFU) >> 2;
}
[[nodiscard]] constexpr std::uint32_t PlaceholderWord(std::uint32_t value) {
    return value & 3;
}
/// The guest can write any word where placeholders go: one with the magic and a word past the last is none.
[[nodiscard]] constexpr bool IsPlaceholder(std::uint32_t value) {
    return (value & 0xFFFF0000U) == PlaceholderMagic && (value & 3) < SlotWords && PlaceholderSlot(value) < SlotCount;
}
static_assert(Placeholder(0, 0) != 0 && (Placeholder(0, 1) & 0xFFFF) != 0 && (Placeholder(0, 2) & 0xFFFF) != 0);

/// The slot whose three words a QMD's grid (words 12 to 14) is, in order, if it is one.
[[nodiscard]] constexpr std::optional<std::uint32_t> GridSlot(std::uint32_t x, std::uint32_t y, std::uint32_t z) {
    if (!IsPlaceholder(x) || x != Placeholder(PlaceholderSlot(x), 0)) {
        return std::nullopt;
    }
    const std::uint32_t slot = PlaceholderSlot(x);
    if (y != Placeholder(slot, 1) || z != Placeholder(slot, 2)) {
        return std::nullopt;
    }
    return slot;
}

/// Whether any of a QMD's grid words is a placeholder.
[[nodiscard]] constexpr bool AnyPlaceholder(std::uint32_t x, std::uint32_t y, std::uint32_t z) {
    return IsPlaceholder(x) || IsPlaceholder(y) || IsPlaceholder(z);
}

// The draw kind. Own port of the mechanism of xDarkWindx/xFritchx c36d853 (nx2_list_draw.h, RasterizerVulkan::
// DrawListWords): the 3D call only moves the two words into the draw's vertex count and first vertex, and the back draws
// indirectly from a draw command the host GPU builds from them. Here the words are placeholders in the two registers
// (as the compute kind's are in the QMD grid), so every array draw that reads them, not only the call's own, finds its
// slot; one that cannot draw from the slot's command reads the words back on the back (DrawReadBack, counted).

/// The 3D registers of an array draw's first vertex and vertex count (Maxwell3D::Regs vertex_buffer.first and .count,
/// checked where they are used).
inline constexpr std::uint32_t DrawFirstRegister = 0x35d;
inline constexpr std::uint32_t DrawCountRegister = 0x35e;

/// Which word of a carried draw entry is the vertex count and which the first vertex, as the 3D call's dry run moved
/// them (the back builds the slot's draw command from them when it snapshots the entry).
struct DrawWords {
    std::uint8_t count{};
    std::uint8_t first{};
    bool operator==(const DrawWords&) const = default;
};

/// Why the back read a carried draw's words back at the draw, and drew with them as under "cut" (counted).
enum class DrawReadBack : std::uint8_t {
    Mixed,             ///< The parameters are not the placeholders the slot's draw command was built for
    NotHeld,           ///< The slot is held by nothing (never expected: logged)
    Instanced,         ///< Not one instance from instance 0: the slot's command draws exactly that
    Quads,             ///< Quads take an index buffer the CPU builds from the count
    TransformFeedback, ///< Transform feedback is on
    Mesh,              ///< A mesh pipeline launches its groups from the count on the CPU
    ResetShader,       ///< The indirect reset replaces the draw and reads the count on the CPU
    Count,
};
inline constexpr std::array<std::string_view, static_cast<std::size_t>(DrawReadBack::Count)> draw_read_back_names{
    "mixed parameters", "slot not held",   "instanced",    "quads",
    "transform feedback", "mesh pipeline", "reset shader"};

/// The slot a non-indexed draw's parameters name, when either is a placeholder.
[[nodiscard]] constexpr std::optional<std::uint32_t> DrawSlot(std::uint32_t count, std::uint32_t first) {
    if (IsPlaceholder(count)) {
        return PlaceholderSlot(count);
    }
    if (IsPlaceholder(first)) {
        return PlaceholderSlot(first);
    }
    return std::nullopt;
}

/// What the back knows at a non-indexed draw whose parameters name a slot (DrawSlot).
struct DrawFacts {
    std::uint32_t count{};
    std::uint32_t first{};
    std::uint32_t instances{};
    std::uint32_t base_instance{};
    bool quads{};
    bool transform_feedback{};
    bool held{};                      ///< The slot is held (SlotTable::Held)
    std::optional<DrawWords> command; ///< The words the slot's draw command was built from, if it has one
};

/// The back at such a draw, before the pipeline is known: none when it may draw indirectly from the slot's command
/// (one instance from 0, the vertex count and first vertex from the words the command was built from), else why it
/// reads the words back. The pipeline's own reasons (Mesh, ResetShader) come after.
[[nodiscard]] constexpr std::optional<DrawReadBack> CheckDraw(std::uint32_t slot, const DrawFacts& facts) {
    if (!facts.held) {
        return DrawReadBack::NotHeld;
    }
    if (!facts.command || facts.count != Placeholder(slot, facts.command->count) ||
        facts.first != Placeholder(slot, facts.command->first)) {
        return DrawReadBack::Mixed;
    }
    if (facts.instances != 1 || facts.base_instance != 0) {
        return DrawReadBack::Instanced;
    }
    if (facts.quads) {
        return DrawReadBack::Quads;
    }
    if (facts.transform_feedback) {
        return DrawReadBack::TransformFeedback;
    }
    return std::nullopt;
}

/// A draw parameter after a read back: the word of its placeholder (`read(slot)` returns the slot's words), or itself.
template <typename Read>
[[nodiscard]] std::uint32_t ResolveWord(std::uint32_t value, Read&& read) {
    if (!IsPlaceholder(value)) {
        return value;
    }
    const std::array<std::uint32_t, SlotWords> words = read(PlaceholderSlot(value));
    return words[PlaceholderWord(value)];
}

/// Who keeps a slot from being taken again (the renderer owns one table; xLichx keeps the same counts in its
/// Nx2ListSlots and FrontHolds). A slot is free when its count is 0:
/// - Acquire gives the front one hold for all of its uses (the macro call that takes the words, the data RAM words and
///   registers that hold placeholders). The front counts those uses itself (FrontHold, FrontDrop, front thread only);
///   when they reach 0 it drops its hold with Release on the back, after everything it sent with the placeholders.
/// - The back holds a slot while an inline QMD it wrote to memory has the slot's placeholders as its grid (NoteQmdGrid,
///   back thread only), until another inline QMD is written at that address.
class SlotTable {
public:
    /// The front: a free slot, held once for the caller; none when every slot is held.
    [[nodiscard]] std::optional<std::uint32_t> Acquire() {
        for (std::uint32_t i = 0; i < SlotCount; ++i) {
            const std::uint32_t slot = (next + i) % SlotCount;
            std::uint32_t expected = 0;
            if (holds[slot].compare_exchange_strong(expected, 1, std::memory_order_acq_rel)) {
                next = slot + 1;
                return slot;
            }
        }
        return std::nullopt;
    }
    /// Any thread: drops one hold. False (nothing dropped) when the slot had none: a caller's error.
    bool Release(std::uint32_t slot) {
        if (slot >= SlotCount) {
            return false;
        }
        std::uint32_t current = holds[slot].load(std::memory_order_acquire);
        while (current != 0) {
            if (holds[slot].compare_exchange_weak(current, current - 1, std::memory_order_acq_rel)) {
                return true;
            }
        }
        return false;
    }
    [[nodiscard]] bool Held(std::uint32_t slot) const {
        return slot < SlotCount && holds[slot].load(std::memory_order_acquire) != 0;
    }
    [[nodiscard]] std::uint32_t Holds(std::uint32_t slot) const {
        return slot < SlotCount ? holds[slot].load(std::memory_order_acquire) : 0;
    }

    /// The front: one more use of the slot's placeholders.
    void FrontHold(std::uint32_t slot) {
        ++front[slot];
    }
    /// The front: one use fewer; true when it was the last (the caller then sends Release to the back).
    [[nodiscard]] bool FrontDrop(std::uint32_t slot) {
        return front[slot] != 0 && --front[slot] == 0;
    }
    [[nodiscard]] std::uint32_t FrontHolds(std::uint32_t slot) const {
        return front[slot];
    }

    /// The back: the inline QMD at `address` was just written with grid words x, y, z. Its placeholders' slots are held
    /// from now on, and those of the QMD written there before are let go (after: a slot in both stays held).
    void NoteQmdGrid(std::uint64_t address, std::uint32_t x, std::uint32_t y, std::uint32_t z) {
        std::array<std::uint32_t, 3> taken{NoSlot, NoSlot, NoSlot};
        std::size_t count = 0;
        for (const std::uint32_t word : {x, y, z}) {
            if (!IsPlaceholder(word)) {
                continue;
            }
            const std::uint32_t slot = PlaceholderSlot(word);
            if (std::find(taken.begin(), taken.end(), slot) == taken.end()) {
                taken[count++] = slot;
            }
        }
        if (count == 0 && qmd_slots.empty()) {
            return;
        }
        for (std::size_t i = 0; i < count; ++i) {
            holds[taken[i]].fetch_add(1, std::memory_order_acq_rel);
        }
        const auto it = qmd_slots.find(address);
        if (it == qmd_slots.end()) {
            if (count != 0) {
                qmd_slots.emplace(address, taken);
            }
            return;
        }
        for (const std::uint32_t slot : it->second) {
            if (slot != NoSlot) {
                Release(slot);
            }
        }
        if (count == 0) {
            qmd_slots.erase(it);
        } else {
            it->second = taken;
        }
    }
    /// The back: QMD addresses whose grid holds slots.
    [[nodiscard]] std::size_t QmdHolders() const {
        return qmd_slots.size();
    }

private:
    static constexpr std::uint32_t NoSlot = ~0U;
    std::array<std::atomic<std::uint32_t>, SlotCount> holds{};
    std::array<std::uint32_t, SlotCount> front{}; ///< The front thread's
    std::uint32_t next{};                          ///< The front thread's: where Acquire looks first
    std::unordered_map<std::uint64_t, std::array<std::uint32_t, 3>> qmd_slots; ///< The back thread's, by QMD address
};

} // namespace VideoCommon::ListIndirect

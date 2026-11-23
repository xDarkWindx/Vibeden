// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <string_view>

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
    Count,
};
inline constexpr std::array<std::string_view, static_cast<std::size_t>(FallBack::Count)> fall_back_names{
    "not a whole call", "resumed",    "other engine", "kind not carried", "front not running macros",
    "call started",     "placement",  "no slot",      "refused by the dry run"};

/// Why the front read carried words back after all (it concretized them: drained the split and read the slots), or why
/// the back did. Counted; the macro then runs on the words themselves, as under "cut".
enum class ReadBack : std::uint8_t {
    Escaped,   ///< A macro used a carried word otherwise than moving it (a branch, an address, any computation)
    Failed,    ///< The dry run of a macro failed: it runs the old way, and fails there as it did
    Sink,      ///< A carried word reached a register the back does not take it over from
    Upload,    ///< A carried word reached an inline upload's data (owed words: not carried yet)
    MacroCode, ///< A macro that sees carried words loads or binds macro code
    Stop,      ///< The split stopped with carried words held
    Grid,      ///< The back met a QMD grid that is not one slot's three placeholders in order
    Count,
};
inline constexpr std::array<std::string_view, static_cast<std::size_t>(ReadBack::Count)> read_back_names{
    "escaped", "dry run failed", "other register", "inline upload", "macro code", "split stopped", "mixed grid"};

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

} // namespace VideoCommon::ListIndirect

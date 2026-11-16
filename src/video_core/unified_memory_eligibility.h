// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

#include "video_core/draw_path_stats.h"

// docs/unified-memory-plan.md 4.2 (UM-1), statistics only: which bindings of a draw could be read straight from the
// game's memory (an imported block of the backing) instead of a copy in the buffer cache, and the first reason why
// not. Pure (integers, arrays and strings; no Vulkan, no tracker, no log): the caller asks the tracker and the device
// memory manager and hands integers in, so the tests run THE decision, THE page table and THE line the emulator logs
// (src/tests/video_core/unified_memory_eligibility.cpp, built by tools/frame-stats-harness).
//
// Threads: State belongs to the thread that prepares draws (BackStats::draw_thread's owner) and to the engine thread
// that applies commands, which is the same one: Maxwell3D::ProcessCBMultiData runs on the back thread with the split
// and on the only thread without it. Plain integers, no atomic, no lock. A site on another thread must not call it.
namespace VideoCommon::UnifiedMemory {

using DrawPathStats::Detail::Ratio;
using DrawPathStats::Detail::PerSecond;
using DrawPathStats::Fixed;

/// The bindings a draw uses, by where the bytes come from.
enum class Kind : std::uint8_t {
    FastUniform,   ///< copied from the game's memory into the stream buffer at the bind
    CachedUniform, ///< a range of a cached buffer
    Vertex,
    Index,
    Storage,       ///< ordinary storage buffer (a range of a cached buffer)
    NativeStorage, ///< storage behind a native pointer
    Count,
};
inline constexpr std::size_t KindCount = static_cast<std::size_t>(Kind::Count);

[[nodiscard]] constexpr const char* Name(Kind kind) {
    switch (kind) {
    case Kind::FastUniform:
        return "fast uniform";
    case Kind::CachedUniform:
        return "cached uniform";
    case Kind::Vertex:
        return "vertex";
    case Kind::Index:
        return "index";
    case Kind::Storage:
        return "storage";
    case Kind::NativeStorage:
        return "native storage";
    case Kind::Count:
        break;
    }
    return "?";
}

/// The first reason a binding cannot be read from the game's memory, in the order of the plan (4.2).
enum class Reason : std::uint8_t {
    NoBuffer,      ///< 1: no buffer or a size of zero
    NotContiguous, ///< 2: not contiguous in the backing, or crossing the border of an import block
    GpuModified,   ///< 3: a page the tracker gives as modified by the GPU (the cache's copy is the truth)
    Misaligned,    ///< 4: (uniform and storage) the offset in the backing is not a multiple of the device minimum
    H3Risk,        ///< 5: a page written by command after an eligible binding of it was used in the same frame
    Eligible,
    Count,
};
inline constexpr std::size_t ReasonCount = static_cast<std::size_t>(Reason::Count);

[[nodiscard]] constexpr bool IsUniform(Kind kind) {
    return kind == Kind::FastUniform || kind == Kind::CachedUniform;
}
/// Whether the device minimum offset alignment applies (vertex and index offsets have none).
[[nodiscard]] constexpr bool ChecksAlignment(Kind kind) {
    return IsUniform(kind) || kind == Kind::Storage || kind == Kind::NativeStorage;
}

/// Size of an import block of the backing (docs/unified-memory-plan.md 2 and 4: blocks of 1 GiB).
inline constexpr std::uint64_t BlockBytes = std::uint64_t{1} << 30;
/// Alignments the offsets are also counted against, besides the device minimum.
inline constexpr std::array<std::uint64_t, 3> ProbeAlignments{16, 64, 256};
inline constexpr unsigned PageBits = 12;
/// Pages of a binding or of a write the table looks at; the rest is counted as not looked at.
inline constexpr std::uint64_t MaxPages = 256;

/// What the caller measured of one binding as the draw uses it.
struct Binding {
    Kind kind{};
    bool has_buffer{};          ///< The binding has a buffer behind it
    std::uint64_t device_addr{};
    std::uint64_t size{};
    std::uint64_t backing_offset{}; ///< Offset of the first byte in the backing; meaningful with `contiguous` only
    bool contiguous{};          ///< The whole range is contiguous in the backing
    bool gpu_modified{};        ///< The tracker gives a page of the range as modified by the GPU
    std::uint64_t min_alignment{}; ///< The device's minimum offset alignment for this kind (0 or 1: none)
};

[[nodiscard]] constexpr bool CrossesBlock(std::uint64_t backing_offset, std::uint64_t size) {
    return size != 0 && backing_offset / BlockBytes != (backing_offset + size - 1) / BlockBytes;
}

[[nodiscard]] constexpr bool IsMisaligned(std::uint64_t backing_offset, std::uint64_t alignment) {
    return alignment > 1 && backing_offset % alignment != 0;
}

/// The decision. `at_risk` (a callable returning bool) is asked only for a binding that passed reasons 1 to 4, so the
/// page table is touched only for those.
template <class RiskQuery>
[[nodiscard]] constexpr Reason Decide(const Binding& binding, RiskQuery&& at_risk) {
    if (!binding.has_buffer || binding.size == 0) {
        return Reason::NoBuffer;
    }
    if (!binding.contiguous || CrossesBlock(binding.backing_offset, binding.size)) {
        return Reason::NotContiguous;
    }
    if (binding.gpu_modified) {
        return Reason::GpuModified;
    }
    if (ChecksAlignment(binding.kind) && IsMisaligned(binding.backing_offset, binding.min_alignment)) {
        return Reason::Misaligned;
    }
    if (at_risk()) {
        return Reason::H3Risk;
    }
    return Reason::Eligible;
}

/// A frame number as the stamp of a cell: never 0 (a cell nobody wrote), and 32 bits are enough to tell this frame
/// from the ones before it.
[[nodiscard]] constexpr std::uint32_t Stamp(std::uint64_t frame) {
    return static_cast<std::uint32_t>(frame % 0xFFFFFFFFu) + 1;
}

struct KindTotals {
    std::uint64_t bindings{}, bytes{};
    std::array<std::uint64_t, ReasonCount> by_reason{};
    std::array<std::uint64_t, ReasonCount> bytes_by_reason{};
    /// Bindings that passed reasons 1 to 3 (uniform and storage kinds) and whose offset is not a multiple of 16, 64, 256.
    std::array<std::uint64_t, ProbeAlignments.size()> unaligned{};
};

struct Totals {
    std::array<KindTotals, KindCount> kinds{};
    std::uint64_t writes{};                 ///< Writes by command noted
    std::uint64_t writes_on_uniform{};      ///< ... that fall on a page bound as uniform in the same frame
    std::uint64_t writes_on_used{};         ///< ... that fall on a page an eligible binding used in the same frame (H3)
    std::uint64_t write_collisions{};       ///< ... counted as on a used page only because the cell held another page
    std::uint64_t writes_truncated{};       ///< Writes longer than MaxPages pages
    std::uint64_t bindings_truncated{};     ///< Bindings longer than MaxPages pages
    std::uint64_t distinct_uniform_pages{}; ///< Pages bound as uniform, once per frame each (cells evicted count again)
    std::uint64_t frames{};                 ///< Frames in which something was noted
    std::uint64_t inline_index_draws{};     ///< Draws with an inline index buffer: not read from memory, not counted
};

/// The statistics of UM-1: the per-page table (direct mapped, fixed size, plain integers) and the counters of the
/// window. A cell keeps one page; a page that finds its cell with another page lost what it had, and the loss is paid
/// as risk (a write that finds another page in the cell counts as on a used page when the cell was used this frame).
template <std::size_t Cells = 8192>
class State {
    static_assert((Cells & (Cells - 1)) == 0, "the cell index is a mask");

public:
    /// Classifies one binding, counts it and, when it is eligible, records its pages as used in this frame.
    Reason Note(const Binding& binding, std::uint64_t frame) {
        const std::uint32_t stamp = Stamp(frame);
        NoteFrame(stamp);
        std::uint64_t first = 0, pages = 0;
        PagesOf(binding.device_addr, binding.size, first, pages, totals.bindings_truncated);
        const Reason reason = Decide(binding, [&] { return AnyRisk(first, pages, stamp); });
        KindTotals& kind = totals.kinds[static_cast<std::size_t>(binding.kind)];
        ++kind.bindings;
        kind.bytes += binding.size;
        ++kind.by_reason[static_cast<std::size_t>(reason)];
        kind.bytes_by_reason[static_cast<std::size_t>(reason)] += binding.size;
        if (reason >= Reason::Misaligned && ChecksAlignment(binding.kind)) {
            for (std::size_t i = 0; i < ProbeAlignments.size(); ++i) {
                kind.unaligned[i] += IsMisaligned(binding.backing_offset, ProbeAlignments[i]) ? 1 : 0;
            }
        }
        if (reason != Reason::NoBuffer) {
            const bool uniform = IsUniform(binding.kind);
            const bool eligible = reason == Reason::Eligible;
            for (std::uint64_t i = 0; i < pages; ++i) {
                Cell& cell = Claim(first + i);
                if (uniform && cell.uniform_seen != stamp) {
                    cell.uniform_seen = stamp;
                    ++totals.distinct_uniform_pages;
                }
                if (eligible) {
                    cell.eligible_use = stamp;
                }
                cell.any_use = stamp;
            }
        }
        return reason;
    }

    /// A write by command (constant buffer data, inline upload, DMA copy) to [device_addr, device_addr + size), taken as
    /// contiguous in device addresses.
    void NoteCommandWrite(std::uint64_t device_addr, std::uint64_t size, std::uint64_t frame) {
        const std::uint32_t stamp = Stamp(frame);
        NoteFrame(stamp);
        ++totals.writes;
        std::uint64_t first = 0, pages = 0;
        PagesOf(device_addr, size, first, pages, totals.writes_truncated);
        bool on_uniform = false, on_used = false, by_collision = false;
        for (std::uint64_t i = 0; i < pages; ++i) {
            Cell& cell = cells[(first + i) & (Cells - 1)];
            if (cell.page_plus_one == first + i + 1) {
                on_uniform |= cell.uniform_seen == stamp;
                if (cell.eligible_use == stamp) {
                    cell.risk = stamp;
                    on_used = true;
                }
            } else if (cell.any_use == stamp) {
                // The page may have been used and evicted by the page that holds the cell now: unknown is risk.
                cell.risk = stamp;
                on_used = true;
                by_collision = true;
            }
        }
        totals.writes_on_uniform += on_uniform ? 1 : 0;
        totals.writes_on_used += on_used ? 1 : 0;
        totals.write_collisions += by_collision ? 1 : 0;
    }

    void NoteInlineIndex() {
        ++totals.inline_index_draws;
    }

    /// The minimum offset alignments of the device (read once by the caller; kept for the line).
    void SetAlignments(std::uint64_t uniform, std::uint64_t storage) {
        uniform_alignment = uniform;
        storage_alignment = storage;
    }
    [[nodiscard]] std::uint64_t UniformAlignment() const {
        return uniform_alignment;
    }
    [[nodiscard]] std::uint64_t StorageAlignment() const {
        return storage_alignment;
    }

    /// The counters of the window; the table stays (the next window's frames compare with it).
    [[nodiscard]] Totals Take() {
        return std::exchange(totals, Totals{});
    }

    /// A new session: nothing of the last game is kept.
    void Reset() {
        cells.fill(Cell{});
        totals = {};
        last_stamp = 0;
        uniform_alignment = storage_alignment = 0;
    }

private:
    struct Cell {
        std::uint64_t page_plus_one{}; ///< The page the cell keeps, +1 (0: none)
        std::uint32_t eligible_use{};  ///< Stamp of the last use by an eligible binding
        std::uint32_t uniform_seen{};  ///< Stamp of the last use by a uniform binding, eligible or not
        std::uint32_t any_use{};       ///< Stamp of the last use by a binding that has a buffer
        std::uint32_t risk{};          ///< Stamp of the last write by command after an eligible use (or its doubt)
    };

    /// The cell of `page`, handed to the page (a cell keeps the page that used it last).
    Cell& Claim(std::uint64_t page) {
        Cell& cell = cells[page & (Cells - 1)];
        if (cell.page_plus_one != page + 1) {
            const std::uint32_t risk = cell.risk; // the doubt about the page that was here stays in the cell
            cell = Cell{};
            cell.risk = risk;
            cell.page_plus_one = page + 1;
        }
        return cell;
    }

    [[nodiscard]] bool AnyRisk(std::uint64_t first, std::uint64_t pages, std::uint32_t stamp) const {
        for (std::uint64_t i = 0; i < pages; ++i) {
            if (cells[(first + i) & (Cells - 1)].risk == stamp) {
                return true;
            }
        }
        return false;
    }

    void NoteFrame(std::uint32_t stamp) {
        if (stamp != last_stamp) {
            last_stamp = stamp;
            ++totals.frames;
        }
    }

    static void PagesOf(std::uint64_t addr, std::uint64_t size, std::uint64_t& first, std::uint64_t& pages,
                        std::uint64_t& truncated) {
        first = addr >> PageBits;
        pages = size == 0 ? 0 : ((addr + size - 1) >> PageBits) - first + 1;
        if (pages > MaxPages) {
            pages = MaxPages;
            ++truncated;
        }
    }

    std::array<Cell, Cells> cells{};
    Totals totals{};
    std::uint32_t last_stamp{};
    std::uint64_t uniform_alignment{}, storage_alignment{};
};

/// The line of the report. `draws`: the draws of the window; `seconds`: its length.
[[nodiscard]] inline std::string Format(const Totals& t, std::uint64_t draws, double seconds,
                                        std::uint64_t uniform_alignment, std::uint64_t storage_alignment) {
    const auto per_draw = [&](std::uint64_t value, int digits) { return Fixed(Ratio(value, draws), digits); };
    const auto percent = [](std::uint64_t part, std::uint64_t whole) { return Fixed(100.0 * Ratio(part, whole), 1); };
    std::string line = "Unified memory eligibility (UM-1), bindings as the draw uses them, per draw; first reason of "
                       "ineligibility, in this order: ";
    for (std::size_t k = 0; k < KindCount; ++k) {
        const KindTotals& kind = t.kinds[k];
        const auto by = [&](Reason reason) { return kind.by_reason[static_cast<std::size_t>(reason)]; };
        line += std::string(k == 0 ? "" : "; ") + Name(static_cast<Kind>(k)) + " " + per_draw(kind.bindings, 2) +
                " bindings of " + per_draw(kind.bytes, 0) + " B: eligible " + percent(by(Reason::Eligible), kind.bindings) +
                "% (" +
                percent(kind.bytes_by_reason[static_cast<std::size_t>(Reason::Eligible)], kind.bytes) +
                "% of bytes), no buffer " + percent(by(Reason::NoBuffer), kind.bindings) + "%, not contiguous or across "
                "a 1 GiB block " + percent(by(Reason::NotContiguous), kind.bindings) + "%, GPU-modified " +
                percent(by(Reason::GpuModified), kind.bindings) + "%";
        if (ChecksAlignment(static_cast<Kind>(k))) {
            line += ", misaligned " + percent(by(Reason::Misaligned), kind.bindings) + "% (past reasons 1 to 3, not "
                    "a multiple of 16 B " + percent(kind.unaligned[0], kind.bindings) + "%, 64 B " +
                    percent(kind.unaligned[1], kind.bindings) + "%, 256 B " + percent(kind.unaligned[2], kind.bindings) +
                    "%)";
        }
        line += ", H3 risk " + percent(by(Reason::H3Risk), kind.bindings) + "%";
    }
    line += ". Writes by command (constant buffer data, inline uploads, buffer cache DMA copies and clears; "
            "other writes of the engines are not counted) " + Fixed(PerSecond(t.writes, seconds), 0) +
            "/s, of which on a page bound as uniform in the same frame " + Fixed(PerSecond(t.writes_on_uniform, seconds), 0) + "/s, on a page an eligible binding "
            "used in the same frame (H3) " + Fixed(PerSecond(t.writes_on_used, seconds), 0) + "/s (of those only by cell "
            "collision " + Fixed(PerSecond(t.write_collisions, seconds), 0) + "/s); distinct pages bound as uniform per "
            "frame " + Fixed(Ratio(t.distinct_uniform_pages, t.frames), 1) + " over " + std::to_string(t.frames) +
            " frames; device minimum offset alignment: uniform " + std::to_string(uniform_alignment) + " B, storage " +
            std::to_string(storage_alignment) + " B (0: not read). Bindings past " + std::to_string(MaxPages) +
            " pages looked at only up to that: " + std::to_string(t.bindings_truncated) + ", writes " +
            std::to_string(t.writes_truncated) + "; draws with an inline index buffer (not counted) " +
            std::to_string(t.inline_index_draws) + ". Not counted: compute, native root tables, transform feedback, "
            "indirect buffers. Interference: one tracker query, one device-memory lookup and one table lookup per binding.";
    return line;
}

} // namespace VideoCommon::UnifiedMemory

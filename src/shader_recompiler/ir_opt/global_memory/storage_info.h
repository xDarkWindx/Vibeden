// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <compare>
#include <functional>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <boost/container/flat_set.hpp>
#include <boost/container/small_vector.hpp>

#include "common/common_types.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/value.h"

// The state of GlobalMemoryToStorageBufferPass while it collects the storage buffers of a program: the types the
// address tracking (address_tracking.h), the pointer arrays and tables (pointer_tables.h), the store extent prover
// (store_extent_prover.h) and the pass share.
// Moved without change from global_memory_to_storage_buffer_pass.cpp (docs/architecture-plan.md 12.6.7, R7).
namespace Shader::Optimization::GlobalMemory {

/// Address in constant buffers to the storage buffer descriptor
struct StorageBufferAddr {
    auto operator<=>(const StorageBufferAddr&) const noexcept = default;

    u32 index;
    u32 offset;
    /// Inventory 7.9.42 (ported from zortos293/lichii 87d84d5): ~0U for a pointer in the constant buffer; otherwise
    /// the pointer is `indirect` bytes past where the constant buffer pointer at index:offset (the holder) points.
    u32 indirect{~0U};
    /// True when the 64-bit cbuf slot holds an Ampere cx[URn] bindless constant-buffer descriptor
    /// ((gpu_va >> 4) in bits [44:0], (size_bytes >> 4) in bits [63:45]).
    bool bindless_cbuf{};
};

/// Block iterator to a global memory instruction and the storage buffer it uses
struct StorageInst {
    StorageBufferAddr storage_buffer;
    IR::Inst* inst;
    IR::Block* block;
};

using boost::container::flat_set;
using boost::container::small_vector;
using StorageBufferSet =
    flat_set<StorageBufferAddr, std::less<StorageBufferAddr>, small_vector<StorageBufferAddr, 16>>;
using StorageInstVector = small_vector<StorageInst, 24>;
using StorageWritesSet =
    flat_set<StorageBufferAddr, std::less<StorageBufferAddr>, small_vector<StorageBufferAddr, 16>>;

/// A Track result: the storage buffer and, for native kernels, every pointer the address can
/// come from.
struct TrackResult {
    std::optional<StorageBufferAddr> storage_buffer;
    small_vector<StorageBufferAddr, 4> candidates;
    /// Inventory 7.9.46 (M17 phase 2): the dynamic pointer leaves the search reached (a constant buffer word read at a
    /// computed offset or index, or a pointer loaded from memory that is not a phase 1 table entry). Their candidates,
    /// if any, are in StorageInfo::dynamic_leaves; they are bound or dropped by the budget, after collection.
    small_vector<const IR::Inst*, 4> dynamic_leaves;
};

/// Inventory 7.9.46: what a dynamic pointer leaf can be, as declared candidates. Array slots and table entries are bound
/// in the bindings the program's direct pointers and phase 1 entries leave free (BindPhaseTwoCandidates).
struct DynamicLeaf {
    /// A pointer array read at index * stride + base with an immediate base: its first slot and its stride.
    struct Array {
        u32 index;
        u32 base;
        u32 stride;
        u32 indirect{~0U};
        auto operator<=>(const Array&) const noexcept = default;
    };
    /// Inventory 7.9.48 point 2: one leaf of a base that is a phi or select of immediates. It creates no array; it is
    /// resolved after the collection against the arrays the program declares with an immediate base.
    struct PhiBase {
        u32 index;
        u32 leaf;
        u32 stride;
        u32 indirect; ///< ~0U for a pointer read from the array; otherwise the entry read through that slot
    };
    small_vector<StorageBufferAddr, 16> array_slots; ///< indirect ~0U
    small_vector<StorageBufferAddr, 16> table_entries; ///< indirect != ~0U; the holder goes with each
    small_vector<Array, 2> arrays;                   ///< the immediate-base arrays this leaf's search recognized
    small_vector<PhiBase, 2> phi_bases;              ///< pointer-slot leaves only (7.9.48: the others are ignored)
    u32 uncovered_phi_bases{};                       ///< phi-base leaves on no declared array (after resolution)
};

/// Inventory 7.9.46: a native global access whose candidates include dynamic pointer leaves. Tracked once a candidate
/// is bound, which only the budget decides.
struct PendingAccess {
    small_vector<StorageBufferAddr, 4> candidates; ///< direct pointers and phase 1 entries, already in the set
    small_vector<const IR::Inst*, 4> leaves;
    bool write;
};

struct StorageInfo {
    StorageBufferSet set;
    StorageInstVector to_replace;
    StorageWritesSet writes;
    bool native_runtime_bounds{};
    /// A store or an atomic stayed global (it is not in to_replace). At run time it may land in any descriptor, so
    /// no descriptor of the program can have a proven write extent (inventory 7.9.26).
    bool global_write_left{};
    /// Global accesses no storage buffer was tracked for (they keep the global memory fallbacks); said once per program.
    u32 untracked_accesses{};
    /// Global accesses whose low address word could not be found (TrackLowAddress failed: an immediate address, or an
    /// IAdd64 with an offset that is not immediate). They keep the global memory fallbacks too; counted apart from
    /// untracked_accesses because the reason differs (docs/native-shader-gaps.md S16.16, H2a).
    u32 no_low_address_accesses{};
    /// Global accesses bound to a storage buffer found only by the unbiased fallback track (R4: a degradation of the
    /// program, informational).
    u32 tracked_without_bias{};
    /// Track results by the instruction the search starts from, for the first attempt and the
    /// unbiased fallback: accesses through the same address share them, and a search can walk
    /// thousands of instructions (the IR does not change while storage buffers are collected).
    /// From Eglantine 0380b062: a 28,102-instruction compute shader took 3.4 s to translate.
    std::unordered_map<const IR::Inst*, TrackResult> first_tracks;
    std::unordered_map<const IR::Inst*, TrackResult> fallback_tracks;
    /// Instructions from which a breadth-first search for the first attempt (or the fallback)
    /// cannot succeed: searches from new addresses otherwise walked again what failed ones had
    /// (725 failing searches of ~5,600 instructions each in a 28,000-instruction compute shader:
    /// 593 ms -> 75 ms). From PokeDinner ce968650.
    std::unordered_set<const IR::Inst*> first_exhausted;
    std::unordered_set<const IR::Inst*> fallback_exhausted;
    /// Inventory 7.9.46: every dynamic pointer leaf a native search reached, with what it declares (nothing outside
    /// phase 2, or for a form phase 2 does not recognize).
    std::unordered_map<const IR::Inst*, DynamicLeaf> dynamic_leaves;
    /// Accesses with dynamic leaves among their candidates, in collection order.
    std::vector<PendingAccess> pending;
    /// Holders past the eighth of one table read, left out and counted as dropped candidates.
    u32 holders_dropped{};
};

} // namespace Shader::Optimization::GlobalMemory

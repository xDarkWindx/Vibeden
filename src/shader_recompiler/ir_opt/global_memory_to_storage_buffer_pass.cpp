// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <unordered_map>
#include <unordered_set>

#include <boost/container/flat_set.hpp>
#include <boost/container/small_vector.hpp>

#include "common/alignment.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/breadth_first_search.h"
#include "shader_recompiler/frontend/ir/ir_emitter.h"
#include "shader_recompiler/frontend/ir/value.h"
#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/ir_opt/passes.h"
#include "shader_recompiler/storage_write_extent.h"

namespace Shader::Optimization {
namespace {
/// Address in constant buffers to the storage buffer descriptor
struct StorageBufferAddr {
    auto operator<=>(const StorageBufferAddr&) const noexcept = default;

    u32 index;
    u32 offset;
    /// Inventory 7.9.42 (ported from zortos293/lichii 87d84d5): ~0U for a pointer in the constant buffer; otherwise
    /// the pointer is `indirect` bytes past where the constant buffer pointer at index:offset (the holder) points.
    u32 indirect{~0U};
};

/// Block iterator to a global memory instruction and the storage buffer it uses
struct StorageInst {
    StorageBufferAddr storage_buffer;
    IR::Inst* inst;
    IR::Block* block;
};

/// Bias towards a certain range of constant buffers when looking for storage buffers
struct Bias {
    u32 index;
    u32 offset_begin;
    u32 offset_end;
    u32 alignment;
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

/// Returns true when the instruction is a global memory instruction
bool IsGlobalMemory(const IR::Inst& inst) {
    switch (inst.GetOpcode()) {
    case IR::Opcode::LoadGlobalS8:
    case IR::Opcode::LoadGlobalU8:
    case IR::Opcode::LoadGlobalS16:
    case IR::Opcode::LoadGlobalU16:
    case IR::Opcode::LoadGlobal32:
    case IR::Opcode::LoadGlobal64:
    case IR::Opcode::LoadGlobal128:
    case IR::Opcode::WriteGlobalS8:
    case IR::Opcode::WriteGlobalU8:
    case IR::Opcode::WriteGlobalS16:
    case IR::Opcode::WriteGlobalU16:
    case IR::Opcode::WriteGlobal32:
    case IR::Opcode::WriteGlobal64:
    case IR::Opcode::WriteGlobal128:
    case IR::Opcode::GlobalAtomicIAdd32:
    case IR::Opcode::GlobalAtomicSMin32:
    case IR::Opcode::GlobalAtomicUMin32:
    case IR::Opcode::GlobalAtomicSMax32:
    case IR::Opcode::GlobalAtomicUMax32:
    case IR::Opcode::GlobalAtomicInc32:
    case IR::Opcode::GlobalAtomicDec32:
    case IR::Opcode::GlobalAtomicAnd32:
    case IR::Opcode::GlobalAtomicOr32:
    case IR::Opcode::GlobalAtomicXor32:
    case IR::Opcode::GlobalAtomicExchange32:
    case IR::Opcode::GlobalAtomicIAdd64:
    case IR::Opcode::GlobalAtomicSMin64:
    case IR::Opcode::GlobalAtomicUMin64:
    case IR::Opcode::GlobalAtomicSMax64:
    case IR::Opcode::GlobalAtomicUMax64:
    case IR::Opcode::GlobalAtomicAnd64:
    case IR::Opcode::GlobalAtomicOr64:
    case IR::Opcode::GlobalAtomicXor64:
    case IR::Opcode::GlobalAtomicExchange64:
    case IR::Opcode::GlobalAtomicIAdd32x2:
    case IR::Opcode::GlobalAtomicSMin32x2:
    case IR::Opcode::GlobalAtomicUMin32x2:
    case IR::Opcode::GlobalAtomicSMax32x2:
    case IR::Opcode::GlobalAtomicUMax32x2:
    case IR::Opcode::GlobalAtomicAnd32x2:
    case IR::Opcode::GlobalAtomicOr32x2:
    case IR::Opcode::GlobalAtomicXor32x2:
    case IR::Opcode::GlobalAtomicExchange32x2:
    case IR::Opcode::GlobalAtomicAddF32:
    case IR::Opcode::GlobalAtomicAddF16x2:
    case IR::Opcode::GlobalAtomicAddF32x2:
    case IR::Opcode::GlobalAtomicMinF16x2:
    case IR::Opcode::GlobalAtomicMinF32x2:
    case IR::Opcode::GlobalAtomicMaxF16x2:
    case IR::Opcode::GlobalAtomicMaxF32x2:
        return true;
    default:
        return false;
    }
}

/// Returns true when the instruction is a global memory instruction
bool IsGlobalMemoryWrite(const IR::Inst& inst) {
    switch (inst.GetOpcode()) {
    case IR::Opcode::WriteGlobalS8:
    case IR::Opcode::WriteGlobalU8:
    case IR::Opcode::WriteGlobalS16:
    case IR::Opcode::WriteGlobalU16:
    case IR::Opcode::WriteGlobal32:
    case IR::Opcode::WriteGlobal64:
    case IR::Opcode::WriteGlobal128:
    case IR::Opcode::GlobalAtomicIAdd32:
    case IR::Opcode::GlobalAtomicSMin32:
    case IR::Opcode::GlobalAtomicUMin32:
    case IR::Opcode::GlobalAtomicSMax32:
    case IR::Opcode::GlobalAtomicUMax32:
    case IR::Opcode::GlobalAtomicInc32:
    case IR::Opcode::GlobalAtomicDec32:
    case IR::Opcode::GlobalAtomicAnd32:
    case IR::Opcode::GlobalAtomicOr32:
    case IR::Opcode::GlobalAtomicXor32:
    case IR::Opcode::GlobalAtomicExchange32:
    case IR::Opcode::GlobalAtomicIAdd64:
    case IR::Opcode::GlobalAtomicSMin64:
    case IR::Opcode::GlobalAtomicUMin64:
    case IR::Opcode::GlobalAtomicSMax64:
    case IR::Opcode::GlobalAtomicUMax64:
    case IR::Opcode::GlobalAtomicAnd64:
    case IR::Opcode::GlobalAtomicOr64:
    case IR::Opcode::GlobalAtomicXor64:
    case IR::Opcode::GlobalAtomicExchange64:
    case IR::Opcode::GlobalAtomicIAdd32x2:
    case IR::Opcode::GlobalAtomicSMin32x2:
    case IR::Opcode::GlobalAtomicUMin32x2:
    case IR::Opcode::GlobalAtomicSMax32x2:
    case IR::Opcode::GlobalAtomicUMax32x2:
    case IR::Opcode::GlobalAtomicAnd32x2:
    case IR::Opcode::GlobalAtomicOr32x2:
    case IR::Opcode::GlobalAtomicXor32x2:
    case IR::Opcode::GlobalAtomicExchange32x2:
    case IR::Opcode::GlobalAtomicAddF32:
    case IR::Opcode::GlobalAtomicAddF16x2:
    case IR::Opcode::GlobalAtomicAddF32x2:
    case IR::Opcode::GlobalAtomicMinF16x2:
    case IR::Opcode::GlobalAtomicMinF32x2:
    case IR::Opcode::GlobalAtomicMaxF16x2:
    case IR::Opcode::GlobalAtomicMaxF32x2:
        return true;
    default:
        return false;
    }
}

/// Converts a global memory opcode to its storage buffer equivalent
IR::Opcode GlobalToStorage(IR::Opcode opcode) {
    switch (opcode) {
    case IR::Opcode::LoadGlobalS8:
        return IR::Opcode::LoadStorageS8;
    case IR::Opcode::LoadGlobalU8:
        return IR::Opcode::LoadStorageU8;
    case IR::Opcode::LoadGlobalS16:
        return IR::Opcode::LoadStorageS16;
    case IR::Opcode::LoadGlobalU16:
        return IR::Opcode::LoadStorageU16;
    case IR::Opcode::LoadGlobal32:
        return IR::Opcode::LoadStorage32;
    case IR::Opcode::LoadGlobal64:
        return IR::Opcode::LoadStorage64;
    case IR::Opcode::LoadGlobal128:
        return IR::Opcode::LoadStorage128;
    case IR::Opcode::WriteGlobalS8:
        return IR::Opcode::WriteStorageS8;
    case IR::Opcode::WriteGlobalU8:
        return IR::Opcode::WriteStorageU8;
    case IR::Opcode::WriteGlobalS16:
        return IR::Opcode::WriteStorageS16;
    case IR::Opcode::WriteGlobalU16:
        return IR::Opcode::WriteStorageU16;
    case IR::Opcode::WriteGlobal32:
        return IR::Opcode::WriteStorage32;
    case IR::Opcode::WriteGlobal64:
        return IR::Opcode::WriteStorage64;
    case IR::Opcode::WriteGlobal128:
        return IR::Opcode::WriteStorage128;
    case IR::Opcode::GlobalAtomicIAdd32:
        return IR::Opcode::StorageAtomicIAdd32;
    case IR::Opcode::GlobalAtomicSMin32:
        return IR::Opcode::StorageAtomicSMin32;
    case IR::Opcode::GlobalAtomicUMin32:
        return IR::Opcode::StorageAtomicUMin32;
    case IR::Opcode::GlobalAtomicSMax32:
        return IR::Opcode::StorageAtomicSMax32;
    case IR::Opcode::GlobalAtomicUMax32:
        return IR::Opcode::StorageAtomicUMax32;
    case IR::Opcode::GlobalAtomicInc32:
        return IR::Opcode::StorageAtomicInc32;
    case IR::Opcode::GlobalAtomicDec32:
        return IR::Opcode::StorageAtomicDec32;
    case IR::Opcode::GlobalAtomicAnd32:
        return IR::Opcode::StorageAtomicAnd32;
    case IR::Opcode::GlobalAtomicOr32:
        return IR::Opcode::StorageAtomicOr32;
    case IR::Opcode::GlobalAtomicXor32:
        return IR::Opcode::StorageAtomicXor32;
    case IR::Opcode::GlobalAtomicExchange32:
        return IR::Opcode::StorageAtomicExchange32;
    case IR::Opcode::GlobalAtomicIAdd64:
        return IR::Opcode::StorageAtomicIAdd64;
    case IR::Opcode::GlobalAtomicSMin64:
        return IR::Opcode::StorageAtomicSMin64;
    case IR::Opcode::GlobalAtomicUMin64:
        return IR::Opcode::StorageAtomicUMin64;
    case IR::Opcode::GlobalAtomicSMax64:
        return IR::Opcode::StorageAtomicSMax64;
    case IR::Opcode::GlobalAtomicUMax64:
        return IR::Opcode::StorageAtomicUMax64;
    case IR::Opcode::GlobalAtomicAnd64:
        return IR::Opcode::StorageAtomicAnd64;
    case IR::Opcode::GlobalAtomicOr64:
        return IR::Opcode::StorageAtomicOr64;
    case IR::Opcode::GlobalAtomicXor64:
        return IR::Opcode::StorageAtomicXor64;
    case IR::Opcode::GlobalAtomicExchange64:
        return IR::Opcode::StorageAtomicExchange64;
    case IR::Opcode::GlobalAtomicIAdd32x2:
        return IR::Opcode::StorageAtomicIAdd32x2;
    case IR::Opcode::GlobalAtomicSMin32x2:
        return IR::Opcode::StorageAtomicSMin32x2;
    case IR::Opcode::GlobalAtomicUMin32x2:
        return IR::Opcode::StorageAtomicUMin32x2;
    case IR::Opcode::GlobalAtomicSMax32x2:
        return IR::Opcode::StorageAtomicSMax32x2;
    case IR::Opcode::GlobalAtomicUMax32x2:
        return IR::Opcode::StorageAtomicUMax32x2;
    case IR::Opcode::GlobalAtomicAnd32x2:
        return IR::Opcode::StorageAtomicAnd32x2;
    case IR::Opcode::GlobalAtomicOr32x2:
        return IR::Opcode::StorageAtomicOr32x2;
    case IR::Opcode::GlobalAtomicXor32x2:
        return IR::Opcode::StorageAtomicXor32x2;
    case IR::Opcode::GlobalAtomicExchange32x2:
        return IR::Opcode::StorageAtomicExchange32x2;
    case IR::Opcode::GlobalAtomicAddF32:
        return IR::Opcode::StorageAtomicAddF32;
    case IR::Opcode::GlobalAtomicAddF16x2:
        return IR::Opcode::StorageAtomicAddF16x2;
    case IR::Opcode::GlobalAtomicMinF16x2:
        return IR::Opcode::StorageAtomicMinF16x2;
    case IR::Opcode::GlobalAtomicMaxF16x2:
        return IR::Opcode::StorageAtomicMaxF16x2;
    case IR::Opcode::GlobalAtomicAddF32x2:
        return IR::Opcode::StorageAtomicAddF32x2;
    case IR::Opcode::GlobalAtomicMinF32x2:
        return IR::Opcode::StorageAtomicMinF32x2;
    case IR::Opcode::GlobalAtomicMaxF32x2:
        return IR::Opcode::StorageAtomicMaxF32x2;
    default:
        throw InvalidArgument("Invalid global memory opcode {}", opcode);
    }
}

/// Returns true when a storage buffer address satisfies a bias
bool MeetsBias(const StorageBufferAddr& storage_buffer, const Bias& bias) noexcept {
    return storage_buffer.index == bias.index && storage_buffer.offset >= bias.offset_begin &&
           storage_buffer.offset < bias.offset_end;
}

struct LowAddrInfo {
    IR::U32 value;
    s32 imm_offset;
};

/// Tries to track the first 32-bits of a global memory instruction
std::optional<LowAddrInfo> TrackLowAddress(IR::Inst* inst) {
    // The first argument is the low level GPU pointer to the global memory instruction
    const IR::Value addr{inst->Arg(0)};
    if (addr.IsImmediate()) {
        // Not much we can do if it's an immediate
        return std::nullopt;
    }
    // This address is expected to either be a PackUint2x32, a IAdd64, or a CompositeConstructU32x2
    IR::Inst* addr_inst{addr.InstRecursive()};
    s32 imm_offset{0};
    if (addr_inst->GetOpcode() == IR::Opcode::IAdd64) {
        // If it's an IAdd64, get the immediate offset it is applying and grab the address
        // instruction. This expects for the instruction to be canonicalized having the address on
        // the first argument and the immediate offset on the second one.
        const IR::U64 imm_offset_value{addr_inst->Arg(1)};
        if (!imm_offset_value.IsImmediate()) {
            return std::nullopt;
        }
        imm_offset = static_cast<s32>(static_cast<s64>(imm_offset_value.U64()));
        const IR::U64 iadd_addr{addr_inst->Arg(0)};
        if (iadd_addr.IsImmediate()) {
            return std::nullopt;
        }
        addr_inst = iadd_addr.InstRecursive();
    }
    // With IAdd64 handled, now PackUint2x32 is expected
    if (addr_inst->GetOpcode() == IR::Opcode::PackUint2x32) {
        // PackUint2x32 is expected to be generated from a vector
        const IR::Value vector{addr_inst->Arg(0)};
        if (vector.IsImmediate()) {
            return std::nullopt;
        }
        addr_inst = vector.InstRecursive();
    }
    // The vector is expected to be a CompositeConstructU32x2
    if (addr_inst->GetOpcode() != IR::Opcode::CompositeConstructU32x2) {
        return std::nullopt;
    }
    // Grab the first argument from the CompositeConstructU32x2, this is the low address.
    return LowAddrInfo{
        .value{IR::U32{addr_inst->Arg(0)}},
        .imm_offset = imm_offset,
    };
}

/// Inventory 7.9.42 (M17 phase 1): the table entry a LoadGlobal64 reads, when its address is a constant buffer pointer
/// of immediate index and offset (the holder; 8-byte aligned) plus an immediate offset (>= 0, a multiple of 8). Ported
/// from zortos293/lichii 87d84d5 (NativePointerCandidates, case LoadGlobal64), the immediate holder form only: a holder
/// behind a phi, a select or a computed array offset is phase 2 and stays untracked. Ours: the entry is declared from
/// the program alone; the reference asks the environment whether the holder is mapped at translation, and a holder or
/// an entry that is null when a draw binds it is a counted null binding here (VideoCommon::ResolveTableEntry).
std::optional<StorageBufferAddr> TableEntryCandidate(const IR::Inst& load) {
    const std::optional<LowAddrInfo> holder_addr{TrackLowAddress(const_cast<IR::Inst*>(&load))};
    if (!holder_addr || holder_addr->value.IsImmediate()) {
        return std::nullopt;
    }
    if (holder_addr->imm_offset < 0 || !Common::IsAligned(holder_addr->imm_offset, 8)) {
        return std::nullopt;
    }
    const IR::Inst* holder{holder_addr->value.InstRecursive()};
    // The low word of a GetCbufU32x2 comes through its first component.
    while (holder->GetOpcode() == IR::Opcode::CompositeExtractU32x2 && holder->Arg(1).IsImmediate() &&
           holder->Arg(1).U32() == 0 && !holder->Arg(0).IsImmediate()) {
        holder = holder->Arg(0).InstRecursive();
    }
    if (holder->GetOpcode() != IR::Opcode::GetCbufU32 && holder->GetOpcode() != IR::Opcode::GetCbufU32x2) {
        return std::nullopt;
    }
    if (!holder->Arg(0).IsImmediate() || !holder->Arg(1).IsImmediate()) {
        return std::nullopt;
    }
    const StorageBufferAddr entry{
        .index = holder->Arg(0).U32(),
        .offset = holder->Arg(1).U32(),
        .indirect = static_cast<u32>(holder_addr->imm_offset),
    };
    if (!Common::IsAligned(entry.offset, 8)) {
        return std::nullopt;
    }
    return entry;
}

/// Bytes of a constant buffer (Tegra::Engines::Maxwell3D::Regs::MaxConstBufferSize). Inventory 7.9.46: an immediate
/// constant buffer offset at or past it cannot be a pointer word (the reference declared cb4:1120403456, the bits of
/// 100.0f, as a slot).
constexpr u32 MAX_CONST_BUFFER_SIZE = 0x10000;
/// Inventory 7.9.46 point 2: the slots one pointer array declares, base + k * stride for k below 16, without asking the
/// environment whether they hold a mapped pointer (zortos293/lichii 87d84d5, NativePointerCandidates, declares as many,
/// asking).
constexpr u32 ARRAY_SLOTS = 16;
/// Inventory 7.9.46 point 3: the constant buffer words one table read may take its holder from through phis and selects.
constexpr u32 MAX_TABLE_HOLDERS = 8;

/// A constant buffer word that can hold a pointer: 8-byte aligned and inside a constant buffer.
bool IsPointerSlot(u64 offset) {
    return offset % 8 == 0 && offset + 8 <= MAX_CONST_BUFFER_SIZE;
}

/// A pointer array read at a computed offset: its first slot and its stride.
struct ArrayForm {
    u32 base;
    u32 stride;
    auto operator<=>(const ArrayForm&) const noexcept = default;
};

/// What an offset (index << shift) + base or index * stride + base reads: an array when the base is immediate, or the
/// leaves of a base that is a phi or select of immediates.
struct OffsetForm {
    std::optional<ArrayForm> array;
    small_vector<u32, 4> phi_base_leaves;
    u32 stride{};
};

/// Inventory 7.9.46 point 2, ported from zortos293/lichii 87d84d5 (DynamicPointerSlots): the array an offset
/// (index << shift) + base or index * stride + base reads, the stride a multiple of 8 and at least 8, the base
/// immediate. Inventory 7.9.48 point 2 (ours): a base that is a phi or select of immediates creates no array; its
/// leaves are returned, to be resolved against the arrays the program declares with an immediate base. A base leaf
/// that is not immediate refuses the form.
OffsetForm DynamicArrayForm(const IR::Value& offset) {
    const auto stride_of = [](const IR::Value& value) -> std::optional<u32> {
        if (value.IsImmediate()) {
            return std::nullopt;
        }
        const IR::Inst* const inst{value.InstRecursive()};
        if (inst->GetOpcode() == IR::Opcode::ShiftLeftLogical32 && inst->Arg(1).IsImmediate() &&
            inst->Arg(1).U32() < 16) {
            return 1U << inst->Arg(1).U32();
        }
        if (inst->GetOpcode() == IR::Opcode::IMul32 && inst->Arg(1).IsImmediate()) {
            return inst->Arg(1).U32();
        }
        return std::nullopt;
    };
    // The immediate leaves of a phi or select of immediates; false when one leaf is not immediate.
    const auto immediate_leaves = [](const IR::Value& root, small_vector<u32, 4>& leaves) {
        small_vector<IR::Value, 8> pending{root};
        std::unordered_set<const IR::Inst*> visited;
        while (!pending.empty()) {
            const IR::Value value{pending.back()};
            pending.pop_back();
            if (value.IsImmediate()) {
                if (std::ranges::find(leaves, value.U32()) == leaves.end()) {
                    leaves.push_back(value.U32());
                }
                continue;
            }
            const IR::Inst* const inst{value.InstRecursive()};
            if (!visited.insert(inst).second) {
                continue;
            }
            if (inst->GetOpcode() == IR::Opcode::Phi) {
                for (size_t arg = 0; arg < inst->NumArgs(); ++arg) {
                    pending.push_back(inst->Arg(arg));
                }
            } else if (inst->GetOpcode() == IR::Opcode::SelectU32) {
                pending.push_back(inst->Arg(1));
                pending.push_back(inst->Arg(2));
            } else {
                return false;
            }
        }
        return true;
    };
    OffsetForm form;
    std::optional<u32> base{0};
    small_vector<u32, 4> phi_leaves;
    std::optional<u32> stride{stride_of(offset)};
    if (!stride && !offset.IsImmediate() && offset.InstRecursive()->GetOpcode() == IR::Opcode::IAdd32) {
        const IR::Inst* const add{offset.InstRecursive()};
        for (size_t arg = 0; arg < 2 && !stride; ++arg) {
            const IR::Value base_value{add->Arg(arg ^ 1)};
            small_vector<u32, 4> leaves;
            if (!base_value.IsImmediate() && !immediate_leaves(base_value, leaves)) {
                continue;
            }
            if ((stride = stride_of(add->Arg(arg)))) {
                if (base_value.IsImmediate()) {
                    base = base_value.U32();
                } else {
                    base.reset();
                    phi_leaves = leaves;
                }
            }
        }
    }
    if (!stride || *stride < 8 || !Common::IsAligned(*stride, 8)) {
        return form;
    }
    form.stride = *stride;
    if (base) {
        if (IsPointerSlot(*base)) {
            form.array = ArrayForm{*base, *stride};
        }
    } else {
        form.phi_base_leaves = phi_leaves;
    }
    return form;
}

/// Inventory 7.9.46 point 2, ported from zortos293/lichii 87d84d5 (CollectPointerSlots): the slots a constant buffer
/// read at a computed offset can take, following phis and selects of the offset. An immediate leaf is one slot when it
/// can be a pointer word (ours: below MAX_CONST_BUFFER_SIZE too); an array of immediate base declares its ARRAY_SLOTS
/// slots that fit in a constant buffer and is recorded in `declared`; a base that is a phi or select of immediates
/// records its pointer-slot leaves in `declared` (7.9.48 point 2; `indirect` says how they are read). A leaf of another
/// form adds nothing.
void CollectPointerSlots(u32 index, const IR::Value& offset, small_vector<StorageBufferAddr, 16>& slots,
                         std::unordered_set<const IR::Inst*>& visited, DynamicLeaf& declared, u32 indirect) {
    const auto add = [&](u64 slot) {
        const StorageBufferAddr pointer{.index = index, .offset = static_cast<u32>(slot)};
        if (IsPointerSlot(slot) && std::ranges::find(slots, pointer) == slots.end()) {
            slots.push_back(pointer);
        }
    };
    if (offset.IsImmediate()) {
        add(offset.U32());
        return;
    }
    const IR::Inst* const inst{offset.InstRecursive()};
    if (!visited.insert(inst).second) {
        return;
    }
    if (const OffsetForm form{DynamicArrayForm(offset)}; form.array || !form.phi_base_leaves.empty()) {
        if (form.array) {
            for (u32 slot = 0; slot < ARRAY_SLOTS; ++slot) {
                add(u64{form.array->base} + u64{slot} * form.array->stride);
            }
            const DynamicLeaf::Array array{index, form.array->base, form.array->stride};
            if (std::ranges::find(declared.arrays, array) == declared.arrays.end()) {
                declared.arrays.push_back(array);
            }
        }
        for (const u32 leaf : form.phi_base_leaves) {
            // 7.9.48 point 2: a leaf that cannot be a pointer word is ignored, and not counted.
            if (!IsPointerSlot(leaf)) {
                continue;
            }
            const DynamicLeaf::PhiBase phi_base{index, leaf, form.stride, indirect};
            if (std::ranges::none_of(declared.phi_bases, [&](const DynamicLeaf::PhiBase& other) {
                    return other.index == index && other.leaf == leaf && other.stride == form.stride &&
                           other.indirect == indirect;
                })) {
                declared.phi_bases.push_back(phi_base);
            }
        }
        return;
    }
    switch (inst->GetOpcode()) {
    case IR::Opcode::Phi:
        for (size_t arg = 0; arg < inst->NumArgs(); ++arg) {
            CollectPointerSlots(index, inst->Arg(arg), slots, visited, declared, indirect);
        }
        break;
    case IR::Opcode::SelectU32:
        CollectPointerSlots(index, inst->Arg(1), slots, visited, declared, indirect);
        CollectPointerSlots(index, inst->Arg(2), slots, visited, declared, indirect);
        break;
    default:
        break;
    }
}

/// Inventory 7.9.46 point 3, ported from zortos293/lichii 87d84d5 (NativePointerCandidates, case LoadGlobal64): the
/// table entries a LoadGlobal64 reads when it is not a phase 1 entry (TableEntryCandidate): its holder is a constant
/// buffer pointer behind phis, selects and ShuffleIndex (at most MAX_TABLE_HOLDERS words; the others are counted in
/// `dropped`), or a slot of a pointer array read at a computed offset. The entry offset is immediate, >= 0, a multiple
/// of 8. Ours: no mapping question for the holder nor the entry.
void DynamicTableEntries(const IR::Inst& load, u32& dropped, DynamicLeaf& declared) {
    small_vector<StorageBufferAddr, 16>& entries{declared.table_entries};
    const std::optional<LowAddrInfo> holder_addr{TrackLowAddress(const_cast<IR::Inst*>(&load))};
    if (!holder_addr || holder_addr->value.IsImmediate()) {
        return;
    }
    if (holder_addr->imm_offset < 0 || !Common::IsAligned(holder_addr->imm_offset, 8)) {
        return;
    }
    const u32 indirect{static_cast<u32>(holder_addr->imm_offset)};
    small_vector<const IR::Inst*, 16> pending{holder_addr->value.InstRecursive()};
    std::unordered_set<const IR::Inst*> visited{pending.front()};
    const auto enqueue = [&](const IR::Value& value) {
        if (!value.IsImmediate() && visited.insert(value.InstRecursive()).second) {
            pending.push_back(value.InstRecursive());
        }
    };
    u32 holders{};
    for (size_t next = 0; next < pending.size(); ++next) {
        const IR::Inst* const holder{pending[next]};
        switch (holder->GetOpcode()) {
        case IR::Opcode::CompositeExtractU32x2:
            if (holder->Arg(1).IsImmediate() && holder->Arg(1).U32() == 0) {
                enqueue(holder->Arg(0));
            }
            continue;
        case IR::Opcode::Phi:
            for (size_t arg = 0; arg < holder->NumArgs(); ++arg) {
                enqueue(holder->Arg(arg));
            }
            continue;
        case IR::Opcode::SelectU32:
            enqueue(holder->Arg(1));
            enqueue(holder->Arg(2));
            continue;
        case IR::Opcode::ShuffleIndex:
            // A pointer made uniform (R2UR broadcasts the first active lane's value).
            enqueue(holder->Arg(0));
            continue;
        case IR::Opcode::GetCbufU32:
        case IR::Opcode::GetCbufU32x2:
            break;
        default:
            continue;
        }
        if (!holder->Arg(0).IsImmediate()) {
            continue;
        }
        const u32 index{holder->Arg(0).U32()};
        const auto add = [&](const StorageBufferAddr& slot) {
            const StorageBufferAddr entry{.index = slot.index, .offset = slot.offset, .indirect = indirect};
            if (std::ranges::find(entries, entry) == entries.end()) {
                entries.push_back(entry);
            }
        };
        if (holder->Arg(1).IsImmediate()) {
            if (!IsPointerSlot(holder->Arg(1).U32())) {
                continue;
            }
            if (holders == MAX_TABLE_HOLDERS) {
                ++dropped;
                continue;
            }
            ++holders;
            add(StorageBufferAddr{.index = index, .offset = holder->Arg(1).U32()});
            continue;
        }
        small_vector<StorageBufferAddr, 16> slots;
        std::unordered_set<const IR::Inst*> slot_visited;
        CollectPointerSlots(index, holder->Arg(1), slots, slot_visited, declared, indirect);
        for (const StorageBufferAddr& slot : slots) {
            add(slot);
        }
    }
}

/// Tries to track the storage buffer address used by a global memory instruction
/// Native searches (inventory 7.9.46): with `leaves`, the dynamic pointer leaves the search reaches are recorded in
/// `info` (as `leaves` of the result); with `phase_two` as well, they declare the slots and entries of phase 2, and
/// ShuffleIndex passes the pointer on.
std::optional<StorageBufferAddr> Track(const IR::Value& value, const Bias* bias, Environment* native_env = nullptr,
                                       small_vector<StorageBufferAddr, 4>* candidates = nullptr,
                                       std::unordered_set<const IR::Inst*>* exhausted = nullptr,
                                       bool table_pointers = false, StorageInfo* info = nullptr,
                                       small_vector<const IR::Inst*, 4>* leaves = nullptr, bool phase_two = false) {
    const auto pred{[bias, native_env](const IR::Inst* inst) -> std::optional<StorageBufferAddr> {
        if (inst->GetOpcode() != IR::Opcode::GetCbufU32 &&
            inst->GetOpcode() != IR::Opcode::GetCbufU32x2) {
            return std::nullopt;
        }
        const IR::Value index{inst->Arg(0)};
        const IR::Value offset{inst->Arg(1)};
        if (!index.IsImmediate()) {
            // Definitely not a storage buffer if it's read from a
            // non-immediate index
            return std::nullopt;
        }
        if (!offset.IsImmediate()) {
            // TODO: Support SSBO arrays
            return std::nullopt;
        }
        const StorageBufferAddr storage_buffer{
            .index = index.U32(),
            .offset = offset.U32(),
        };
        const u32 alignment{bias ? bias->alignment : 8U};
        if (!Common::IsAligned(storage_buffer.offset, alignment)) {
            // The SSBO pointer has to be aligned
            return std::nullopt;
        }
        if (bias && !MeetsBias(storage_buffer, *bias)) {
            // We have to blacklist some addresses in case we wrongly
            // point to them
            return std::nullopt;
        }
        if (native_env && !native_env->IsCbufStorageBufferPointer(storage_buffer.index,
                                                                 storage_buffer.offset)) {
            return std::nullopt;
        }
        return storage_buffer;
    }};
    if (!native_env) {
        // The predicate depends only on the bias: each caller keeps one set per bias.
        // A pointer loaded from memory is a new address, not an offset into the buffer that
        // supplied it. Do not follow that load back to its own constant-buffer descriptor.
        const auto stop_at_memory = [](IR::Value operand) {
            if (!operand.IsImmediate() && IsGlobalMemory(*operand.InstRecursive())) {
                return IR::Value{u32{0}};
            }
            return operand;
        };
        return exhausted ? IR::BreadthFirstSearchPruned(value, pred, *exhausted, stop_at_memory)
                         : BreadthFirstSearch(value, pred, stop_at_memory);
    }
    // A base pointer survives addition and selection, but not multiplication or a
    // predicate calculation. Searching those expressions can find strides first.
    small_vector<const IR::Inst*, 16> pending;
    const auto enqueue = [&](const IR::Value& candidate) {
        if (candidate.IsImmediate()) return;
        const auto* candidate_inst = candidate.InstRecursive();
        if (std::ranges::find(pending, candidate_inst) == pending.end()) {
            pending.push_back(candidate_inst);
        }
    };
    enqueue(value);
    // Keep searching after the first pointer: a phi of a predicated address (for example a register
    // that held another buffer's address before) can reach several pointers.
    std::optional<StorageBufferAddr> first;
    small_vector<StorageBufferAddr, 4> others;
    // Candidates are told apart by offset (as before 7.9.42: the index is not compared) and by the table entry, so the
    // five entries of one table are five candidates.
    const auto add_candidate = [&](const StorageBufferAddr& result) {
        const auto same = [&](const StorageBufferAddr& o) {
            return o.offset == result.offset && o.indirect == result.indirect;
        };
        if (!first) {
            first = result;
        } else if (!same(*first) && std::ranges::find_if(others, same) == others.end()) {
            others.push_back(result);
        }
    };
    // Inventory 7.9.46: a leaf is recorded once per program with what it declares, and once per search.
    const auto add_leaf = [&](const IR::Inst* leaf, auto&& declare) {
        if (!info || !leaves) {
            return;
        }
        if (!info->dynamic_leaves.contains(leaf)) {
            DynamicLeaf declared;
            if (phase_two) {
                declare(declared);
            }
            info->dynamic_leaves.emplace(leaf, std::move(declared));
        }
        if (std::ranges::find(*leaves, leaf) == leaves->end()) {
            leaves->push_back(leaf);
        }
    };
    for (size_t next = 0; next < pending.size(); ++next) {
        const auto* inst = pending[next];
        if (const auto result = pred(inst)) {
            add_candidate(*result);
            continue;
        }
        switch (inst->GetOpcode()) {
        case IR::Opcode::IAdd32:
        case IR::Opcode::Phi:
            for (size_t arg = inst->NumArgs(); arg--;) enqueue(inst->Arg(arg));
            break;
        case IR::Opcode::SelectU32:
            enqueue(inst->Arg(1));
            enqueue(inst->Arg(2));
            break;
        case IR::Opcode::CompositeExtractU32x2:
            if (inst->Arg(1).IsImmediate() && inst->Arg(1).U32() == 0) {
                enqueue(inst->Arg(0));
            }
            break;
        case IR::Opcode::ShuffleIndex:
            // Inventory 7.9.46 (ported from zortos293/lichii 87d84d5): a pointer made uniform (R2UR broadcasts the
            // first active lane's value). Phase 2 only, so that no other program finds new candidates.
            if (phase_two) {
                enqueue(inst->Arg(0));
            }
            break;
        case IR::Opcode::GetCbufU32:
        case IR::Opcode::GetCbufU32x2:
            // Not a pointer word of immediate index and offset (pred): a word read at a computed offset or index is
            // a dynamic pointer leaf. Phase 2 declares the slots of a computed offset (inventory 7.9.46 point 2).
            if (!inst->Arg(0).IsImmediate() || !inst->Arg(1).IsImmediate()) {
                add_leaf(inst, [inst](DynamicLeaf& declared) {
                    if (inst->Arg(0).IsImmediate()) {
                        std::unordered_set<const IR::Inst*> visited;
                        CollectPointerSlots(inst->Arg(0).U32(), inst->Arg(1), declared.array_slots, visited, declared,
                                            ~0U);
                    }
                });
            }
            break;
        case IR::Opcode::LoadGlobal64:
            // Inventory 7.9.42 (M17 phase 1): a pointer loaded from the memory a constant buffer pointer points to.
            if (table_pointers) {
                if (const auto entry = TableEntryCandidate(*inst)) {
                    add_candidate(*entry);
                    break;
                }
            }
            // Any other loaded pointer is a dynamic pointer leaf; phase 2 declares the entries of a holder behind a
            // phi, a select or an array slot (inventory 7.9.46 point 3).
            add_leaf(inst, [inst, info](DynamicLeaf& declared) {
                DynamicTableEntries(*inst, info->holders_dropped, declared);
            });
            break;
        default:
            break;
        }
    }
    if (candidates && first) {
        candidates->push_back(*first);
        candidates->insert(candidates->end(), others.begin(), others.end());
    }
    return first;
}

/// Collects the storage buffer used by a global memory instruction and the instruction itself
void CollectStorageBuffers(IR::Block& block, IR::Inst& inst, StorageInfo& info, Environment& env,
                           bool table_pointers, bool phase_two) {
    // NVN puts storage buffers in a specific range, we have to bias towards these addresses to
    // avoid getting false positives
    static constexpr Bias nvn_bias{
        .index = 0,
        .offset_begin = 0x100,
        .offset_end = 0x700,
        .alignment = 16,
    };
    // Track the low address of the instruction
    const std::optional<LowAddrInfo> low_addr_info{TrackLowAddress(&inst)};
    if (!low_addr_info) {
        // Failed to track the low address, use NVN fallbacks (counted for the program, S15-D40 and S16.16 H2a)
        ++info.no_low_address_accesses;
        info.global_write_left |= IsGlobalMemoryWrite(inst); // no low address
        return;
    }
    const bool native = env.HasNativeRegisterCopies();
    // First try to find storage buffers in the NVN address
    const IR::U32 low_addr{low_addr_info->value};
    // Native kernels use eight-byte pointer arguments, without NVN descriptor spacing.
    // Applying the NVN bias can skip the pointer and select a dimension or stride instead.
    TrackResult immediate;
    const auto cached_track = [&](auto& cache, auto&& track) -> const TrackResult& {
        if (low_addr.IsImmediate()) {
            immediate = track();
            return immediate;
        }
        const IR::Inst* const start{low_addr.InstRecursive()};
        if (const auto it = cache.find(start); it != cache.end()) {
            return it->second;
        }
        return cache.emplace(start, track()).first->second;
    };
    const TrackResult& first_track = cached_track(info.first_tracks, [&] {
        TrackResult result;
        result.storage_buffer = Track(low_addr, native ? nullptr : &nvn_bias, native ? &env : nullptr,
                                      native ? &result.candidates : nullptr,
                                      native ? nullptr : &info.first_exhausted, native && table_pointers,
                                      native ? &info : nullptr, native ? &result.dynamic_leaves : nullptr,
                                      native && phase_two);
        return result;
    });
    const small_vector<StorageBufferAddr, 4>& candidates = first_track.candidates;
    std::optional<StorageBufferAddr> storage_buffer{first_track.storage_buffer};
    // Inventory 7.9.46 (M17 phase 2): an access with a phase 2 slot or entry among its candidates stays global. Its
    // direct pointers and phase 1 entries are bound now; the slots and entries are bound or dropped by the budget
    // (BindPhaseTwoCandidates), which also says whether the access is tracked. Without phase 2 candidates the access
    // goes on as before, so no program without the forms changes.
    const bool declares_phase_two{std::ranges::any_of(first_track.dynamic_leaves, [&info](const IR::Inst* leaf) {
        const DynamicLeaf& declared{info.dynamic_leaves.at(leaf)};
        return !declared.array_slots.empty() || !declared.table_entries.empty() || !declared.phi_bases.empty();
    })};
    if (declares_phase_two) {
        const bool write{IsGlobalMemoryWrite(inst)};
        for (const StorageBufferAddr& candidate : candidates) {
            info.set.insert(candidate);
            if (write) {
                info.writes.insert(candidate);
            }
            if (candidate.indirect != ~0U) {
                info.set.insert(StorageBufferAddr{.index = candidate.index, .offset = candidate.offset});
            }
        }
        info.pending.push_back(PendingAccess{
            .candidates = candidates,
            .leaves = first_track.dynamic_leaves,
            .write = write,
        });
        info.global_write_left |= write; // phase 2 candidates
        return;
    }
    // Inventory 7.9.42: an access through a table entry stays global even with that one candidate. The entry's pointer is
    // read by the backend through the holder's buffer, so it cannot be a constant buffer word to rebase on.
    const bool table_entry{std::ranges::any_of(candidates, [](const StorageBufferAddr& c) { return c.indirect != ~0U; })};
    if (native && (candidates.size() > 1 || table_entry)) {
        // The address may come from any of several pointers, so a single storage buffer cannot be
        // chosen statically. Bind them all and keep the access global: the backend then picks the
        // buffer whose bound range contains the address at run time.
        for (const StorageBufferAddr& candidate : candidates) {
            info.set.insert(candidate);
            if (IsGlobalMemoryWrite(inst)) {
                info.writes.insert(candidate);
            }
            if (candidate.indirect != ~0U) {
                // The holder goes with its entry: the backend reads the entry through the holder's buffer.
                info.set.insert(StorageBufferAddr{.index = candidate.index, .offset = candidate.offset});
            }
        }
        info.native_runtime_bounds = true;
        info.global_write_left |= IsGlobalMemoryWrite(inst); // several candidates
        return;
    }
    if (!storage_buffer) {
        // If it fails, track without a bias
        storage_buffer = cached_track(info.fallback_tracks, [&] {
            TrackResult result;
            result.storage_buffer = Track(low_addr, nullptr, native ? &env : nullptr, nullptr,
                                          native ? nullptr : &info.fallback_exhausted);
            return result;
        }).storage_buffer;
        if (!storage_buffer) {
            // If that also fails, use NVN fallbacks (counted for the program, S15-D40)
            ++info.untracked_accesses;
            info.global_write_left |= IsGlobalMemoryWrite(inst); // no pointer
            return;
        }
        LOG_DEBUG(Shader, "Storage buffer tracked without bias, index {} offset {}",
                    storage_buffer->index, storage_buffer->offset);
    }
    // Collect storage buffer and the instruction
    if (IsGlobalMemoryWrite(inst)) {
        info.writes.insert(*storage_buffer);
    }
    info.set.insert(*storage_buffer);
    info.to_replace.push_back(StorageInst{
        .storage_buffer{*storage_buffer},
        .inst = &inst,
        .block = &block,
    });
}

/// Returns the offset in indices (not bytes) for an equivalent storage instruction
IR::U32 StorageOffset(IR::Block& block, IR::Inst& inst, StorageBufferAddr buffer, u32 alignment) {
    IR::IREmitter ir{block, IR::Block::InstructionList::s_iterator_to(inst)};
    IR::U32 offset;
    if (const std::optional<LowAddrInfo> low_addr{TrackLowAddress(&inst)}) {
        offset = low_addr->value;
        if (low_addr->imm_offset != 0) {
            offset = ir.IAdd(offset, ir.Imm32(low_addr->imm_offset));
        }
    } else {
        offset = ir.UConvert(32, IR::U64{inst.Arg(0)});
    }
    // Subtract the least significant 32 bits from the guest offset. The result is the storage
    // buffer offset in bytes.
    IR::U32 low_cbuf{ir.GetCbuf(ir.Imm32(buffer.index), ir.Imm32(buffer.offset))};

    // Align the offset base to match the host alignment requirements
    low_cbuf = ir.BitwiseAnd(low_cbuf, ir.Imm32(~(alignment - 1U)));
    return ir.ISub(offset, low_cbuf);
}

/// Replace a global memory load instruction with its storage buffer equivalent
void ReplaceLoad(IR::Block& block, IR::Inst& inst, const IR::U32& storage_index,
                 const IR::U32& offset) {
    const IR::Opcode new_opcode{GlobalToStorage(inst.GetOpcode())};
    const auto it{IR::Block::InstructionList::s_iterator_to(inst)};
    const IR::Value value{&*block.PrependNewInst(it, new_opcode, {storage_index, offset})};
    inst.ReplaceUsesWith(value);
}

/// Replace a global memory write instruction with its storage buffer equivalent
void ReplaceWrite(IR::Block& block, IR::Inst& inst, const IR::U32& storage_index,
                  const IR::U32& offset) {
    const IR::Opcode new_opcode{GlobalToStorage(inst.GetOpcode())};
    const auto it{IR::Block::InstructionList::s_iterator_to(inst)};
    block.PrependNewInst(it, new_opcode, {storage_index, offset, inst.Arg(1)});
    inst.Invalidate();
}

/// Replace an atomic operation on global memory instruction with its storage buffer equivalent
void ReplaceAtomic(IR::Block& block, IR::Inst& inst, const IR::U32& storage_index,
                   const IR::U32& offset) {
    const IR::Opcode new_opcode{GlobalToStorage(inst.GetOpcode())};
    const auto it{IR::Block::InstructionList::s_iterator_to(inst)};
    const IR::Value value{
        &*block.PrependNewInst(it, new_opcode, {storage_index, offset, inst.Arg(1)})};
    inst.ReplaceUsesWith(value);
}

/// Replace a global memory instruction with its storage buffer equivalent
void Replace(IR::Block& block, IR::Inst& inst, const IR::U32& storage_index,
             const IR::U32& offset) {
    switch (inst.GetOpcode()) {
    case IR::Opcode::LoadGlobalS8:
    case IR::Opcode::LoadGlobalU8:
    case IR::Opcode::LoadGlobalS16:
    case IR::Opcode::LoadGlobalU16:
    case IR::Opcode::LoadGlobal32:
    case IR::Opcode::LoadGlobal64:
    case IR::Opcode::LoadGlobal128:
        return ReplaceLoad(block, inst, storage_index, offset);
    case IR::Opcode::WriteGlobalS8:
    case IR::Opcode::WriteGlobalU8:
    case IR::Opcode::WriteGlobalS16:
    case IR::Opcode::WriteGlobalU16:
    case IR::Opcode::WriteGlobal32:
    case IR::Opcode::WriteGlobal64:
    case IR::Opcode::WriteGlobal128:
        return ReplaceWrite(block, inst, storage_index, offset);
    case IR::Opcode::GlobalAtomicIAdd32:
    case IR::Opcode::GlobalAtomicSMin32:
    case IR::Opcode::GlobalAtomicUMin32:
    case IR::Opcode::GlobalAtomicSMax32:
    case IR::Opcode::GlobalAtomicUMax32:
    case IR::Opcode::GlobalAtomicInc32:
    case IR::Opcode::GlobalAtomicDec32:
    case IR::Opcode::GlobalAtomicAnd32:
    case IR::Opcode::GlobalAtomicOr32:
    case IR::Opcode::GlobalAtomicXor32:
    case IR::Opcode::GlobalAtomicExchange32:
    case IR::Opcode::GlobalAtomicIAdd64:
    case IR::Opcode::GlobalAtomicSMin64:
    case IR::Opcode::GlobalAtomicUMin64:
    case IR::Opcode::GlobalAtomicSMax64:
    case IR::Opcode::GlobalAtomicUMax64:
    case IR::Opcode::GlobalAtomicAnd64:
    case IR::Opcode::GlobalAtomicOr64:
    case IR::Opcode::GlobalAtomicXor64:
    case IR::Opcode::GlobalAtomicExchange64:
    case IR::Opcode::GlobalAtomicIAdd32x2:
    case IR::Opcode::GlobalAtomicSMin32x2:
    case IR::Opcode::GlobalAtomicUMin32x2:
    case IR::Opcode::GlobalAtomicSMax32x2:
    case IR::Opcode::GlobalAtomicUMax32x2:
    case IR::Opcode::GlobalAtomicAnd32x2:
    case IR::Opcode::GlobalAtomicOr32x2:
    case IR::Opcode::GlobalAtomicXor32x2:
    case IR::Opcode::GlobalAtomicExchange32x2:
    case IR::Opcode::GlobalAtomicAddF32:
    case IR::Opcode::GlobalAtomicAddF16x2:
    case IR::Opcode::GlobalAtomicAddF32x2:
    case IR::Opcode::GlobalAtomicMinF16x2:
    case IR::Opcode::GlobalAtomicMinF32x2:
    case IR::Opcode::GlobalAtomicMaxF16x2:
    case IR::Opcode::GlobalAtomicMaxF32x2:
        return ReplaceAtomic(block, inst, storage_index, offset);
    default:
        throw InvalidArgument("Invalid global memory opcode {}", inst.GetOpcode());
    }
}

/// Bytes a store or an atomic writes from its address.
u32 GlobalWriteWidth(IR::Opcode opcode) {
    switch (opcode) {
    case IR::Opcode::WriteGlobalS8:
    case IR::Opcode::WriteGlobalU8:
        return 1;
    case IR::Opcode::WriteGlobalS16:
    case IR::Opcode::WriteGlobalU16:
        return 2;
    case IR::Opcode::WriteGlobal32:
    case IR::Opcode::GlobalAtomicIAdd32:
    case IR::Opcode::GlobalAtomicSMin32:
    case IR::Opcode::GlobalAtomicUMin32:
    case IR::Opcode::GlobalAtomicSMax32:
    case IR::Opcode::GlobalAtomicUMax32:
    case IR::Opcode::GlobalAtomicInc32:
    case IR::Opcode::GlobalAtomicDec32:
    case IR::Opcode::GlobalAtomicAnd32:
    case IR::Opcode::GlobalAtomicOr32:
    case IR::Opcode::GlobalAtomicXor32:
    case IR::Opcode::GlobalAtomicExchange32:
    case IR::Opcode::GlobalAtomicAddF32:
    case IR::Opcode::GlobalAtomicAddF16x2:
    case IR::Opcode::GlobalAtomicMinF16x2:
    case IR::Opcode::GlobalAtomicMaxF16x2:
        return 4;
    case IR::Opcode::WriteGlobal64:
    case IR::Opcode::GlobalAtomicIAdd64:
    case IR::Opcode::GlobalAtomicSMin64:
    case IR::Opcode::GlobalAtomicUMin64:
    case IR::Opcode::GlobalAtomicSMax64:
    case IR::Opcode::GlobalAtomicUMax64:
    case IR::Opcode::GlobalAtomicAnd64:
    case IR::Opcode::GlobalAtomicOr64:
    case IR::Opcode::GlobalAtomicXor64:
    case IR::Opcode::GlobalAtomicExchange64:
    case IR::Opcode::GlobalAtomicIAdd32x2:
    case IR::Opcode::GlobalAtomicSMin32x2:
    case IR::Opcode::GlobalAtomicUMin32x2:
    case IR::Opcode::GlobalAtomicSMax32x2:
    case IR::Opcode::GlobalAtomicUMax32x2:
    case IR::Opcode::GlobalAtomicAnd32x2:
    case IR::Opcode::GlobalAtomicOr32x2:
    case IR::Opcode::GlobalAtomicXor32x2:
    case IR::Opcode::GlobalAtomicExchange32x2:
    case IR::Opcode::GlobalAtomicAddF32x2:
    case IR::Opcode::GlobalAtomicMinF32x2:
    case IR::Opcode::GlobalAtomicMaxF32x2:
        return 8;
    case IR::Opcode::WriteGlobal128:
        return 16;
    default:
        throw InvalidArgument("Invalid global memory write opcode {}", opcode);
    }
}

/// The write extent of one store, or why it has none.
struct StoreProof {
    StorageWriteExtent extent;
    StorageWriteProof reason{StorageWriteProof::Proven};
    u32 detail{};
};

/// Inventory 7.9.26. Proves, for the stores to one storage buffer, that the low address is
///
///   pointer word + constant + sum(stride * gl_LocalInvocationID) + sum(stride * gl_WorkGroupID)
///
/// and reads the constant and the strides. It only reads the IR. The operations it accepts are exact modulo 2^32,
/// which is the arithmetic of the offset StorageOffset emits (low address - aligned pointer word, in U32): with a
/// constant below 2^31 and strides that fit 32 bits, the offset of every invocation is at or below the same sum
/// computed without wrapping, so the sum at the largest IDs bounds all of them. Anything else is unknown, with the
/// reason; inexact operations (and, or, min, max, select, phi, bit fields, right shifts) are left out on purpose.
class StoreExtentProver {
public:
    explicit StoreExtentProver(StorageBufferAddr buffer_) : buffer{buffer_} {}

    StoreProof Prove(IR::Inst& store) {
        const std::optional<LowAddrInfo> low_addr{TrackLowAddress(&store)};
        if (!low_addr) {
            // Not reached for an instruction of to_replace (CollectStorageBuffers requires it); never a silent pass.
            return Fail(StorageWriteProof::NotAffine, static_cast<u32>(store.GetOpcode()));
        }
        Term address{Evaluate(low_addr->value, 0)};
        if (address.reason != StorageWriteProof::Proven) {
            return Fail(address.reason, address.detail);
        }
        if (address.pointer != 1) {
            // Without the pointer the address is not in this buffer; twice the pointer is not an offset from it.
            return Fail(StorageWriteProof::NotAffine, static_cast<u32>(IR::Opcode::GetCbufU32));
        }
        // The immediate of the IAdd64, as StorageOffset adds it: in U32.
        const u32 start{address.constant + static_cast<u32>(low_addr->imm_offset)};
        if (static_cast<s32>(start) < 0) {
            return Fail(StorageWriteProof::NegativeStart, 0);
        }
        const u32 width{GlobalWriteWidth(store.GetOpcode())};
        if (start > (std::numeric_limits<u32>::max)() - width) {
            return Fail(StorageWriteProof::OutOfRange, 0);
        }
        StoreProof proof;
        proof.extent.bounded = true;
        proof.extent.const_end = start + width;
        for (size_t i = 0; i < 3; ++i) {
            proof.extent.local_stride[i] = static_cast<u32>(address.local[i]);
            proof.extent.group_stride[i] = static_cast<u32>(address.group[i]);
        }
        return proof;
    }

private:
    /// A value as multiples of the pointer word and of the IDs plus a constant. The constant wraps as U32 does; the
    /// coefficients never pass 32 bits (OutOfRange instead), so they are the real multiples.
    struct Term {
        StorageWriteProof reason{StorageWriteProof::Proven};
        u32 detail{};
        u64 pointer{};
        u32 constant{};
        std::array<u64, 3> local{};
        std::array<u64, 3> group{};
    };

    /// An address expression is a few additions and a multiplication; a longer chain is not worth walking.
    static constexpr u32 MAX_DEPTH = 64;
    static constexpr u64 MAX_COEFFICIENT = (std::numeric_limits<u32>::max)();

    /// `detail` is the opcode of the first node refused for NotAffine and zero for the other reasons.
    static StoreProof Fail(StorageWriteProof reason, u32 detail) {
        StoreProof proof;
        proof.reason = reason;
        proof.detail = detail;
        return proof;
    }

    static Term Unknown(StorageWriteProof reason, IR::Opcode opcode) {
        Term term;
        term.reason = reason;
        term.detail = reason == StorageWriteProof::NotAffine ? static_cast<u32>(opcode) : 0;
        return term;
    }

    template <typename Func>
    static bool ForEachCoefficient(Term& lhs, const Term& rhs, Func&& func) {
        if (!func(lhs.pointer, rhs.pointer)) {
            return false;
        }
        for (size_t i = 0; i < 3; ++i) {
            if (!func(lhs.local[i], rhs.local[i]) || !func(lhs.group[i], rhs.group[i])) {
                return false;
            }
        }
        return true;
    }

    static Term Add(Term lhs, const Term& rhs) {
        const bool fits{ForEachCoefficient(lhs, rhs, [](u64& a, u64 b) {
            if (a > MAX_COEFFICIENT - b) {
                return false;
            }
            a += b;
            return true;
        })};
        if (!fits) {
            return Unknown(StorageWriteProof::OutOfRange, IR::Opcode::IAdd32);
        }
        lhs.constant += rhs.constant;
        return lhs;
    }

    static Term Multiply(Term term, u32 factor, IR::Opcode opcode) {
        const bool fits{ForEachCoefficient(term, term, [factor](u64& a, u64) {
            if (factor != 0 && a > MAX_COEFFICIENT / factor) {
                return false;
            }
            a *= factor;
            return true;
        })};
        if (!fits) {
            return Unknown(StorageWriteProof::OutOfRange, opcode);
        }
        term.constant *= factor;
        return term;
    }

    [[nodiscard]] bool IsPointerWord(const IR::Inst& cbuf) const {
        const IR::Value index{cbuf.Arg(0)};
        const IR::Value offset{cbuf.Arg(1)};
        return index.IsImmediate() && offset.IsImmediate() && index.U32() == buffer.index &&
               offset.U32() == buffer.offset;
    }

    Term Evaluate(const IR::Value& unresolved, u32 depth) {
        const IR::Value value{unresolved.Resolve()};
        if (value.IsImmediate()) {
            if (value.Type() != IR::Type::U32) {
                return Unknown(StorageWriteProof::NotAffine, IR::Opcode::Void);
            }
            Term term;
            term.constant = value.U32();
            return term;
        }
        if (depth > MAX_DEPTH) {
            return Unknown(StorageWriteProof::TooDeep, IR::Opcode::Void);
        }
        const IR::Inst* const inst{value.InstRecursive()};
        if (const auto it{known.find(inst)}; it != known.end()) {
            return it->second;
        }
        const Term term{EvaluateInst(*inst, depth)};
        // TooDeep depends on where the walk started, so it is not remembered; every other answer is the same from
        // any start. A failure stops the walk of its store at once, so nothing is walked twice without this either.
        if (term.reason != StorageWriteProof::TooDeep) {
            known.emplace(inst, term);
        }
        return term;
    }

    Term EvaluateInst(const IR::Inst& inst, u32 depth) {
        const IR::Opcode opcode{inst.GetOpcode()};
        switch (opcode) {
        case IR::Opcode::GetCbufU32: {
            // Only the pointer of this very descriptor: another constant buffer word is a value of the guest.
            if (!IsPointerWord(inst)) {
                return Unknown(StorageWriteProof::NotAffine, opcode);
            }
            Term term;
            term.pointer = 1;
            return term;
        }
        case IR::Opcode::CompositeExtractU32x2: {
            // The low word of the pointer read as a pair, as Track accepts it.
            const IR::Value vector{inst.Arg(0).Resolve()};
            const IR::Value element{inst.Arg(1)};
            if (vector.IsImmediate() || !element.IsImmediate() || element.U32() != 0) {
                return Unknown(StorageWriteProof::NotAffine, opcode);
            }
            const IR::Inst* const pair{vector.InstRecursive()};
            if (pair->GetOpcode() != IR::Opcode::GetCbufU32x2 || !IsPointerWord(*pair)) {
                return Unknown(StorageWriteProof::NotAffine, opcode);
            }
            Term term;
            term.pointer = 1;
            return term;
        }
        case IR::Opcode::CompositeExtractU32x3: {
            const IR::Value vector{inst.Arg(0).Resolve()};
            const IR::Value element{inst.Arg(1)};
            if (vector.IsImmediate() || !element.IsImmediate() || element.U32() >= 3) {
                return Unknown(StorageWriteProof::NotAffine, opcode);
            }
            Term term;
            switch (vector.InstRecursive()->GetOpcode()) {
            case IR::Opcode::LocalInvocationId:
                term.local[element.U32()] = 1;
                return term;
            case IR::Opcode::WorkgroupId:
                term.group[element.U32()] = 1;
                return term;
            default:
                return Unknown(StorageWriteProof::NotAffine, opcode);
            }
        }
        case IR::Opcode::IAdd32: {
            const Term lhs{Evaluate(inst.Arg(0), depth + 1)};
            if (lhs.reason != StorageWriteProof::Proven) {
                return lhs;
            }
            const Term rhs{Evaluate(inst.Arg(1), depth + 1)};
            if (rhs.reason != StorageWriteProof::Proven) {
                return rhs;
            }
            return Add(lhs, rhs);
        }
        case IR::Opcode::ISub32: {
            // Only a constant is subtracted: minus an ID or minus the pointer is not a non-negative stride.
            const IR::Value subtrahend{inst.Arg(1).Resolve()};
            if (!subtrahend.IsImmediate()) {
                return Unknown(StorageWriteProof::NotAffine, opcode);
            }
            Term term{Evaluate(inst.Arg(0), depth + 1)};
            if (term.reason == StorageWriteProof::Proven) {
                term.constant -= subtrahend.U32();
            }
            return term;
        }
        case IR::Opcode::IMul32: {
            const IR::Value lhs{inst.Arg(0).Resolve()};
            const IR::Value rhs{inst.Arg(1).Resolve()};
            if (!lhs.IsImmediate() && !rhs.IsImmediate()) {
                return Unknown(StorageWriteProof::NotAffine, opcode);
            }
            const u32 factor{rhs.IsImmediate() ? rhs.U32() : lhs.U32()};
            if (static_cast<s32>(factor) < 0) {
                // A negative factor is a stride downwards.
                return Unknown(StorageWriteProof::NotAffine, opcode);
            }
            const Term term{Evaluate(rhs.IsImmediate() ? lhs : rhs, depth + 1)};
            return term.reason == StorageWriteProof::Proven ? Multiply(term, factor, opcode) : term;
        }
        case IR::Opcode::ShiftLeftLogical32: {
            const IR::Value shift{inst.Arg(1).Resolve()};
            if (!shift.IsImmediate() || shift.U32() >= 32) {
                return Unknown(StorageWriteProof::NotAffine, opcode);
            }
            const Term term{Evaluate(inst.Arg(0), depth + 1)};
            // A left shift below 32 is the multiplication by its power of two, modulo 2^32.
            return term.reason == StorageWriteProof::Proven ? Multiply(term, u32{1} << shift.U32(), opcode) : term;
        }
        default:
            // Includes Phi: a value that changes along a loop has no single constant and stride.
            return Unknown(StorageWriteProof::NotAffine, opcode);
        }
    }

    StorageBufferAddr buffer;
    std::unordered_map<const IR::Inst*, Term> known;
};

/// What the stores to one storage buffer prove, together.
struct BufferWriteProof {
    StorageWriteExtent extent;
    StorageWriteProof reason{StorageWriteProof::NotWritten};
    u32 detail{};
};

/// Inventory 7.9.26: the write extent of every storage buffer of the program, in the order of info.set. Runs before
/// the instructions are replaced and changes none.
small_vector<BufferWriteProof, 16> ProveWriteExtents(const StorageInfo& info, Environment& env,
                                                     const IR::Program& program) {
    small_vector<BufferWriteProof, 16> proofs(info.set.size());
    const bool native_compute{env.HasNativeRegisterCopies() && program.stage == Stage::Compute};
    if (!native_compute || info.global_write_left) {
        const StorageWriteProof reason{native_compute ? StorageWriteProof::GlobalWriteLeft
                                                      : StorageWriteProof::NotNativeCompute};
        size_t index{};
        for (const StorageBufferAddr& storage_buffer : info.set) {
            // With a global write left, a buffer the program does not write by name can still be written.
            if (info.global_write_left || info.writes.contains(storage_buffer)) {
                proofs[index].reason = reason;
            }
            ++index;
        }
        return proofs;
    }
    small_vector<StoreExtentProver, 16> provers;
    for (const StorageBufferAddr& storage_buffer : info.set) {
        provers.emplace_back(storage_buffer);
    }
    for (const StorageInst& storage_inst : info.to_replace) {
        if (!IsGlobalMemoryWrite(*storage_inst.inst)) {
            continue;
        }
        const size_t index{info.set.index_of(info.set.find(storage_inst.storage_buffer))};
        BufferWriteProof& proof{proofs[index]};
        if (proof.reason != StorageWriteProof::NotWritten && proof.reason != StorageWriteProof::Proven) {
            // One store without a proof already made the whole buffer unknown.
            continue;
        }
        const StoreProof store{provers[index].Prove(*storage_inst.inst)};
        if (store.reason != StorageWriteProof::Proven) {
            proof.extent = StorageWriteExtent{};
            proof.reason = store.reason;
            proof.detail = store.detail;
            continue;
        }
        if (proof.reason == StorageWriteProof::NotWritten) {
            proof.extent = store.extent;
            proof.reason = StorageWriteProof::Proven;
        } else {
            MergeStorageWriteExtent(proof.extent, store.extent);
        }
    }
    return proofs;
}
/// Inventory 7.9.46 point 1: the storage buffers a stage binds. Graphics Info::MAX_GRAPHICS_SSBOS; compute what the host
/// says (zero is MAX_GRAPHICS_SSBOS), never above Info::MAX_SSBOS; both cut by the device's descriptor set limit.
size_t StorageBufferLimit(const HostTranslateInfo& host_info, Stage stage) {
    size_t limit{Info::MAX_GRAPHICS_SSBOS};
    if (stage == Stage::Compute && host_info.max_compute_storage_buffers != 0) {
        limit = (std::min)(size_t{host_info.max_compute_storage_buffers}, Info::MAX_SSBOS);
    }
    if (host_info.max_descriptor_set_storage_buffers != 0) {
        limit = (std::min)(limit, size_t{host_info.max_descriptor_set_storage_buffers});
    }
    return limit;
}

/// Inventory 7.9.46 point 5: binds the phase 2 candidates in the bindings the direct pointers and the phase 1 entries
/// leave free, in a fixed order: array slots by (constant buffer, offset), then table entries (each with its holder) in
/// the same order. What does not fit is counted in `dropped`, never left out in silence. Then says, for every access
/// with phase 2 candidates, whether one of its candidates is bound (tracked), and counts the dynamic pointer leaves no
/// bound descriptor covers.
/// Inventory 7.9.48 point 2: resolves the phi-base leaves once the collection is over, so the result does not depend
/// on the order of blocks. A leaf on an array the program declares with an immediate base (same constant buffer, same
/// stride, at one of its ARRAY_SLOTS slots) takes as candidates the slots it can reach (leaf + j * stride) that are
/// already declared (as pointer slots, or as table entries with the same indirect offset); no descriptor is added. A
/// leaf on no declared array has no candidate and is counted (DynamicLeaf::uncovered_phi_bases).
void ResolvePhiBases(StorageInfo& info) {
    flat_set<DynamicLeaf::Array> arrays;
    StorageBufferSet declared_slots;
    StorageBufferSet declared_entries;
    for (const auto& [leaf, declared] : info.dynamic_leaves) {
        arrays.insert(declared.arrays.begin(), declared.arrays.end());
        declared_slots.insert(declared.array_slots.begin(), declared.array_slots.end());
        declared_entries.insert(declared.table_entries.begin(), declared.table_entries.end());
    }
    const auto on_array = [&arrays](const DynamicLeaf::PhiBase& phi_base) {
        return std::ranges::any_of(arrays, [&phi_base](const DynamicLeaf::Array& array) {
            return array.index == phi_base.index && array.stride == phi_base.stride && phi_base.leaf >= array.base &&
                   (phi_base.leaf - array.base) % array.stride == 0 &&
                   (phi_base.leaf - array.base) / array.stride < ARRAY_SLOTS;
        });
    };
    for (auto& [leaf, declared] : info.dynamic_leaves) {
        for (const DynamicLeaf::PhiBase& phi_base : declared.phi_bases) {
            if (!on_array(phi_base)) {
                ++declared.uncovered_phi_bases;
                continue;
            }
            for (u32 slot = 0; slot < ARRAY_SLOTS; ++slot) {
                const u64 offset{u64{phi_base.leaf} + u64{slot} * phi_base.stride};
                if (!IsPointerSlot(offset)) {
                    break;
                }
                const StorageBufferAddr candidate{
                    .index = phi_base.index, .offset = static_cast<u32>(offset), .indirect = phi_base.indirect};
                auto& candidates{phi_base.indirect == ~0U ? declared.array_slots : declared.table_entries};
                const auto& known{phi_base.indirect == ~0U ? declared_slots : declared_entries};
                if (known.contains(candidate) && std::ranges::find(candidates, candidate) == candidates.end()) {
                    candidates.push_back(candidate);
                }
            }
        }
    }
}

void BindPhaseTwoCandidates(StorageInfo& info, size_t limit, Info& program_info) {
    ResolvePhiBases(info);
    StorageBufferSet slots;
    StorageBufferSet entries;
    for (const auto& [leaf, declared] : info.dynamic_leaves) {
        slots.insert(declared.array_slots.begin(), declared.array_slots.end());
        entries.insert(declared.table_entries.begin(), declared.table_entries.end());
    }
    u32 dropped{info.holders_dropped};
    for (const StorageBufferAddr& slot : slots) {
        if (info.set.contains(slot)) {
            continue;
        }
        if (info.set.size() < limit) {
            info.set.insert(slot);
        } else {
            ++dropped;
        }
    }
    for (const StorageBufferAddr& entry : entries) {
        if (info.set.contains(entry)) {
            continue;
        }
        const StorageBufferAddr holder{.index = entry.index, .offset = entry.offset};
        const size_t needed{info.set.contains(holder) ? 1U : 2U};
        if (info.set.size() + needed <= limit) {
            info.set.insert(entry);
            info.set.insert(holder);
        } else {
            ++dropped;
        }
    }
    const auto leaf_bound = [&info](const IR::Inst* leaf) {
        const DynamicLeaf& declared{info.dynamic_leaves.at(leaf)};
        const auto bound = [&info](const StorageBufferAddr& c) { return info.set.contains(c); };
        return std::ranges::any_of(declared.array_slots, bound) || std::ranges::any_of(declared.table_entries, bound);
    };
    for (const PendingAccess& access : info.pending) {
        const bool tracked{!access.candidates.empty() || std::ranges::any_of(access.leaves, leaf_bound)};
        if (!tracked) {
            ++info.untracked_accesses;
            continue;
        }
        info.native_runtime_bounds = true;
        if (access.write) {
            for (const IR::Inst* const leaf : access.leaves) {
                const DynamicLeaf& declared{info.dynamic_leaves.at(leaf)};
                info.writes.insert(declared.array_slots.begin(), declared.array_slots.end());
                info.writes.insert(declared.table_entries.begin(), declared.table_entries.end());
            }
        }
    }
    // A leaf with no bound candidate counts once; a phi-base leaf value on no declared array (7.9.48) counts once
    // each, and stands for its read when that read has nothing bound.
    u32 undeclared{};
    for (const auto& [leaf, declared] : info.dynamic_leaves) {
        undeclared += declared.uncovered_phi_bases;
        if (declared.uncovered_phi_bases == 0 && !leaf_bound(leaf)) {
            ++undeclared;
        }
    }
    program_info.storage_candidates_dropped = dropped;
    program_info.undeclared_dynamic_pointer_leaves = undeclared;
}
} // Anonymous namespace

void GlobalMemoryToStorageBufferPass(Environment& env, IR::Program& program, const HostTranslateInfo& host_info) {
    StorageInfo info;
    // Inventory 7.9.46: phase 2 only in compute (the reference lost the device with these forms in graphics, 749e026c14).
    const bool phase_two{host_info.native_table_pointers == NativeTablePointers::Bind &&
                         program.stage == Stage::Compute};
    for (IR::Block* const block : program.post_order_blocks) {
        for (IR::Inst& inst : block->Instructions()) {
            if (!IsGlobalMemory(inst)) {
                continue;
            }
            CollectStorageBuffers(*block, inst, info, env,
                                  host_info.native_table_pointers != NativeTablePointers::Off, phase_two);
        }
    }
    // Inventory 7.9.42: refused with its reason, not an overflow of the static_vector (and a backend never sees more
    // descriptors than the host binds per stage). Inventory 7.9.46: the direct pointers and the phase 1 entries are
    // not budgeted; the phase 2 candidates take what they leave.
    const size_t limit{StorageBufferLimit(host_info, program.stage)};
    if (info.set.size() > limit) {
        throw RuntimeError("Storage buffer limit: {} storage buffers, at most {}", info.set.size(), limit);
    }
    BindPhaseTwoCandidates(info, limit, program.info);
    // S15-D40: the count goes to the program; the pipeline cache, which has its hash, says it (NoteUntrackedGlobalAccesses).
    program.info.untracked_global_accesses = info.untracked_accesses;
    program.info.untracked_global_no_low_address = info.no_low_address_accesses;
    program.info.native_global_bounds |= info.native_runtime_bounds;
    const auto write_proofs{ProveWriteExtents(info, env, program)};
    size_t proof_index{};
    for (const StorageBufferAddr& storage_buffer : info.set) {
        const BufferWriteProof& proof{write_proofs[proof_index++]};
        program.info.storage_buffers_descriptors.push_back({
            .cbuf_index = storage_buffer.index,
            .cbuf_offset = storage_buffer.offset,
            .count = 1,
            .is_written = info.writes.contains(storage_buffer),
            .write_extent = proof.extent,
            .write_proof = proof.reason,
            .write_proof_detail = proof.detail,
            .indirect_offset = storage_buffer.indirect,
        });
    }
    for (const StorageInst& storage_inst : info.to_replace) {
        const StorageBufferAddr storage_buffer{storage_inst.storage_buffer};
        const auto it{info.set.find(storage_inst.storage_buffer)};
        const IR::U32 index{IR::Value{static_cast<u32>(info.set.index_of(it))}};
        IR::Block* const block{storage_inst.block};
        IR::Inst* const inst{storage_inst.inst};
        const IR::U32 offset{
            StorageOffset(*block, *inst, storage_buffer, u32(host_info.min_ssbo_alignment))};
        Replace(*block, *inst, index, offset);
    }
}

void JoinStorageInfo(Info& base, Info& source) {
    base.native_global_bounds |= source.native_global_bounds;
    auto& descriptors = base.storage_buffers_descriptors;
    for (auto& desc : source.storage_buffers_descriptors) {
        auto it{std::ranges::find_if(descriptors, [&desc](const auto& existing) {
            return desc.cbuf_index == existing.cbuf_index &&
                   desc.cbuf_offset == existing.cbuf_offset && desc.count == existing.count &&
                   desc.indirect_offset == existing.indirect_offset;
        })};
        if (it != descriptors.end()) {
            // Inventory 7.9.26: two writers bound both (an unknown one makes it unknown); a reader changes nothing
            // about what the other writes.
            if (desc.is_written && it->is_written) {
                const bool both_proven{it->write_extent.bounded && desc.write_extent.bounded};
                if (it->write_extent.bounded && !both_proven) {
                    it->write_proof = desc.write_proof;
                    it->write_proof_detail = desc.write_proof_detail;
                }
                MergeStorageWriteExtent(it->write_extent, desc.write_extent);
            } else if (desc.is_written) {
                it->write_extent = desc.write_extent;
                it->write_proof = desc.write_proof;
                it->write_proof_detail = desc.write_proof_detail;
            }
            it->is_written |= desc.is_written;
            continue;
        }
        if (descriptors.size() >= Info::MAX_GRAPHICS_SSBOS) {
            // Inventory 7.9.42: the two vertex stages together, refused as one program would be.
            throw RuntimeError("Storage buffer limit: more than {} storage buffers in the joined vertex stages",
                               Info::MAX_GRAPHICS_SSBOS);
        }
        descriptors.push_back(desc);
    }
}

} // namespace Shader::Optimization

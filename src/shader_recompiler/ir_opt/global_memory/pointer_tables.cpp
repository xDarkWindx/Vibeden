// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <optional>
#include <unordered_set>

#include "common/alignment.h"
#include "shader_recompiler/ir_opt/global_memory/address_tracking.h"
#include "shader_recompiler/ir_opt/global_memory/pointer_tables.h"

// Moved without change from global_memory_to_storage_buffer_pass.cpp (docs/architecture-plan.md 12.6.7, R7).
namespace Shader::Optimization::GlobalMemory {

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

namespace {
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

void CollectPointerSlotsImpl(u32 index, const IR::Value& offset, u64 add_offset,
                             small_vector<StorageBufferAddr, 16>& slots,
                             std::unordered_set<const IR::Inst*>& visited, DynamicLeaf& declared,
                             u32 indirect) {
    const auto add = [&](u64 slot) {
        const StorageBufferAddr pointer{.index = index, .offset = static_cast<u32>(slot)};
        // A predicate, not std::ranges::find: with clang-cl the MSVC STL takes its vectorized find for this 12-byte
        // trivially comparable struct and stops the build ("unexpected size").
        if (IsPointerSlot(slot) &&
            std::ranges::none_of(slots, [&](const StorageBufferAddr& other) { return other == pointer; })) {
            slots.push_back(pointer);
        }
    };
    if (offset.IsImmediate()) {
        add(u64{offset.U32()} + add_offset);
        return;
    }
    const IR::Inst* const inst{offset.InstRecursive()};
    if (inst->GetOpcode() == IR::Opcode::IAdd32) {
        // Peel constant byte offsets added outside a Phi/Select of scaled array indices (e.g.
        // IAdd32(Phi(Undef, wg << 5), 8) for the second pointer field in a 32-byte copy descriptor).
        if (inst->Arg(0).IsImmediate()) {
            CollectPointerSlotsImpl(index, inst->Arg(1), add_offset + inst->Arg(0).U32(), slots,
                                    visited, declared, indirect);
            return;
        }
        if (inst->Arg(1).IsImmediate()) {
            CollectPointerSlotsImpl(index, inst->Arg(0), add_offset + inst->Arg(1).U32(), slots,
                                    visited, declared, indirect);
            return;
        }
    }
    if (!visited.insert(inst).second) {
        return;
    }
    if (const OffsetForm form{DynamicArrayForm(offset)}; form.array || !form.phi_base_leaves.empty()) {
        if (form.array) {
            const u64 shifted_base{u64{form.array->base} + add_offset};
            if (IsPointerSlot(shifted_base)) {
                const DynamicLeaf::Array array{index, static_cast<u32>(shifted_base), form.array->stride, indirect};
                if (std::ranges::none_of(declared.arrays, // as for the slots above
                                         [&](const DynamicLeaf::Array& other) { return other == array; })) {
                    declared.arrays.push_back(array);
                }
            }
        }
        for (const u32 leaf : form.phi_base_leaves) {
            // 7.9.48 point 2: a leaf that cannot be a pointer word is ignored, and not counted.
            const u64 shifted_leaf{u64{leaf} + add_offset};
            if (!IsPointerSlot(shifted_leaf)) {
                continue;
            }
            const DynamicLeaf::PhiBase phi_base{index, static_cast<u32>(shifted_leaf), form.stride, indirect};
            if (std::ranges::none_of(declared.phi_bases, [&](const DynamicLeaf::PhiBase& other) {
                    return other.index == index && other.leaf == phi_base.leaf && other.stride == form.stride &&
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
            CollectPointerSlotsImpl(index, inst->Arg(arg), add_offset, slots, visited, declared, indirect);
        }
        break;
    case IR::Opcode::SelectU32:
        CollectPointerSlotsImpl(index, inst->Arg(1), add_offset, slots, visited, declared, indirect);
        CollectPointerSlotsImpl(index, inst->Arg(2), add_offset, slots, visited, declared, indirect);
        break;
    default:
        break;
    }
}
} // Anonymous namespace

/// Inventory 7.9.46 point 2, ported from zortos293/lichii 87d84d5 (CollectPointerSlots): the slots a constant buffer
/// read at a computed offset can take, following phis and selects of the offset. An immediate leaf is one slot when it
/// can be a pointer word (ours: below MAX_CONST_BUFFER_SIZE too); an array of immediate base is recorded in `declared`
/// (expanded to ARRAY_SLOTS static slots or bound via a runtime-coalesced pool in BindPhaseTwoCandidates); a base that
/// is a phi or select of immediates records its pointer-slot leaves in `declared` (7.9.48 point 2; `indirect` says how
/// they are read). A leaf of another form adds nothing.
void CollectPointerSlots(u32 index, const IR::Value& offset, small_vector<StorageBufferAddr, 16>& slots,
                         std::unordered_set<const IR::Inst*>& visited, DynamicLeaf& declared, u32 indirect) {
    CollectPointerSlotsImpl(index, offset, 0, slots, visited, declared, indirect);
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
            if (std::ranges::none_of(entries, // a predicate: see CollectPointerSlots
                                     [&](const StorageBufferAddr& other) { return other == entry; })) {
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

namespace {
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
                if (known.contains(candidate) && // a predicate: see CollectPointerSlots
                    std::ranges::none_of(candidates,
                                         [&](const StorageBufferAddr& other) { return other == candidate; })) {
                    candidates.push_back(candidate);
                }
            }
        }
    }
}
/// Expand immediate-base arrays into static ARRAY_SLOTS candidates (fallback when the host does not support
/// runtime-coalesced dynamic pointer pools).
void ExpandStaticArraySlots(StorageInfo& info) {
    for (auto& [leaf, declared] : info.dynamic_leaves) {
        for (const DynamicLeaf::Array& array : declared.arrays) {
            auto& target{array.indirect == ~0U ? declared.array_slots : declared.table_entries};
            for (u32 slot = 0; slot < ARRAY_SLOTS; ++slot) {
                const u64 offset{u64{array.base} + u64{slot} * array.stride};
                if (!IsPointerSlot(offset)) {
                    break;
                }
                const StorageBufferAddr candidate{
                    .index = array.index, .offset = static_cast<u32>(offset), .indirect = array.indirect};
                if (std::ranges::none_of(target,
                                         [&](const StorageBufferAddr& other) { return other == candidate; })) {
                    target.push_back(candidate);
                }
            }
        }
    }
}

/// Resolve phi-base leaves against declared dynamic pointer arrays (unbounded k >= 0) for the runtime-coalesced pool.
void ResolvePooledPhiBases(StorageInfo& info) {
    small_vector<DynamicLeaf::Array, 8> all_arrays;
    for (const auto& [leaf, declared] : info.dynamic_leaves) {
        for (const DynamicLeaf::Array& array : declared.arrays) {
            if (std::ranges::none_of(all_arrays, [&](const DynamicLeaf::Array& other) {
                    return other.index == array.index && other.base == array.base &&
                           other.stride == array.stride;
                })) {
                all_arrays.push_back(array);
            }
        }
    }
    for (auto& [leaf, declared] : info.dynamic_leaves) {
        for (const DynamicLeaf::PhiBase& phi_base : declared.phi_bases) {
            const auto match{std::ranges::find_if(all_arrays, [&phi_base](const DynamicLeaf::Array& array) {
                return array.index == phi_base.index && array.stride == phi_base.stride &&
                       phi_base.leaf >= array.base && (phi_base.leaf - array.base) % array.stride == 0;
            })};
            if (match == all_arrays.end()) {
                ++declared.uncovered_phi_bases;
                continue;
            }
            const DynamicLeaf::Array covered{match->index, match->base, match->stride, phi_base.indirect};
            if (std::ranges::none_of(declared.arrays,
                                     [&](const DynamicLeaf::Array& other) { return other == covered; })) {
                declared.arrays.push_back(covered);
            }
        }
    }
}
} // Anonymous namespace

void BindPhaseTwoCandidates(StorageInfo& info, size_t limit, Info& program_info, bool use_dynamic_pool) {
    if (use_dynamic_pool) {
        ResolvePooledPhiBases(info);
    } else {
        ExpandStaticArraySlots(info);
        ResolvePhiBases(info);
    }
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
    if (use_dynamic_pool) {
        // Collect deduplicated dynamic pointer arrays and mark which ones are written by any PendingAccess.
        small_vector<DynamicPointerArray, 8> pool_arrays;
        const auto add_array = [&](const DynamicLeaf::Array& arr, bool is_written) {
            const auto it{std::ranges::find_if(pool_arrays, [&](const DynamicPointerArray& existing) {
                return existing.cbuf_index == arr.index && existing.base_offset == arr.base &&
                       existing.stride == arr.stride && existing.indirect_offset == arr.indirect;
            })};
            if (it != pool_arrays.end()) {
                it->is_written |= is_written;
            } else {
                pool_arrays.push_back(DynamicPointerArray{
                    .cbuf_index = arr.index,
                    .base_offset = arr.base,
                    .stride = arr.stride,
                    .indirect_offset = arr.indirect,
                    .is_written = is_written,
                });
            }
        };
        for (const auto& [leaf, declared] : info.dynamic_leaves) {
            for (const DynamicLeaf::Array& arr : declared.arrays) {
                add_array(arr, false);
            }
        }
        for (const PendingAccess& access : info.pending) {
            if (!access.write) {
                continue;
            }
            for (const IR::Inst* const leaf : access.leaves) {
                const DynamicLeaf& declared{info.dynamic_leaves.at(leaf)};
                for (const DynamicLeaf::Array& arr : declared.arrays) {
                    add_array(arr, true);
                }
            }
        }
        if (!pool_arrays.empty()) {
            const size_t avail{info.set.size() < limit ? limit - info.set.size() : 0U};
            if (avail > 0) {
                program_info.dynamic_storage_pool_size = static_cast<u32>(
                    (std::min)(avail, size_t{Info::MAX_DYNAMIC_STORAGE_POOL_SLOTS}));
                program_info.dynamic_pointer_arrays = std::move(pool_arrays);
            } else {
                dropped += static_cast<u32>(pool_arrays.size());
            }
        }
    }
    const bool pool_active{program_info.dynamic_storage_pool_size > 0};
    const auto leaf_bound = [&info, pool_active](const IR::Inst* leaf) {
        const DynamicLeaf& declared{info.dynamic_leaves.at(leaf)};
        const auto bound = [&info](const StorageBufferAddr& c) { return info.set.contains(c); };
        return std::ranges::any_of(declared.array_slots, bound) ||
               std::ranges::any_of(declared.table_entries, bound) ||
               (pool_active && !declared.arrays.empty());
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

} // namespace Shader::Optimization::GlobalMemory

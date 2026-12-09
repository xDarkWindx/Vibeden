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
#include "shader_recompiler/frontend/ir/breadth_first_search.h"
#include "shader_recompiler/ir_opt/global_memory/address_tracking.h"
#include "shader_recompiler/ir_opt/global_memory/pointer_tables.h"
#include "shader_recompiler/ir_opt/global_memory_opcodes.h"

// Moved without change from global_memory_to_storage_buffer_pass.cpp (docs/architecture-plan.md 12.6.7, R7).
namespace Shader::Optimization::GlobalMemory {
namespace {
/// Bias towards a certain range of constant buffers when looking for storage buffers
struct Bias {
    u32 index;
    u32 offset_begin;
    u32 offset_end;
    u32 alignment;
};
} // Anonymous namespace

/// Returns true when the instruction is a global memory instruction (global_memory_opcodes.h, R2 of
/// docs/architecture-plan.md 12.6: one table for the family).
bool IsGlobalMemory(const IR::Inst& inst) {
    return GlobalMemory::IsGlobalMemory(inst.GetOpcode());
}

/// Returns true when the instruction is a global store or atomic
bool IsGlobalMemoryWrite(const IR::Inst& inst) {
    return GlobalMemory::IsGlobalMemoryWrite(inst.GetOpcode());
}

namespace {
/// Returns true when a storage buffer address satisfies a bias
bool MeetsBias(const StorageBufferAddr& storage_buffer, const Bias& bias) noexcept {
    return storage_buffer.index == bias.index && storage_buffer.offset >= bias.offset_begin &&
           storage_buffer.offset < bias.offset_end;
}
} // Anonymous namespace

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

namespace {
/// Extracts (cbuf_index, cbuf_offset) from a direct 32-bit constant buffer read, either
/// GetCbufU32(bank, off) or CompositeExtractU32x2(GetCbufU32x2(bank, off), lane).
std::optional<std::pair<u32, u32>> DirectCbufWord(const IR::Value& value) {
    const IR::Value resolved{value.Resolve()};
    if (resolved.IsImmediate()) {
        return std::nullopt;
    }
    const IR::Inst* inst{resolved.InstRecursive()};
    u32 lane_bytes{0};
    if (inst->GetOpcode() == IR::Opcode::CompositeExtractU32x2) {
        if (!inst->Arg(1).IsImmediate() || inst->Arg(0).IsImmediate()) {
            return std::nullopt;
        }
        lane_bytes = inst->Arg(1).U32() * 4;
        inst = inst->Arg(0).InstRecursive();
        if (inst->GetOpcode() != IR::Opcode::GetCbufU32x2) {
            return std::nullopt;
        }
    } else if (inst->GetOpcode() != IR::Opcode::GetCbufU32) {
        return std::nullopt;
    }
    if (!inst->Arg(0).IsImmediate() || !inst->Arg(1).IsImmediate()) {
        return std::nullopt;
    }
    return std::pair{inst->Arg(0).U32(), inst->Arg(1).U32() + lane_bytes};
}

/// Recognizes the 64-bit address decode emitted by Ampere cx[URn][offset] lowering:
///   lo = ShiftLeftLogical32(cbuf[bank][off], 4)
///   hi = BitwiseOr32(ShiftLeftLogical32(BitwiseAnd32(cbuf[bank][off + 4], 0x1fff), 4),
///                    ShiftRightLogical32(cbuf[bank][off], 28))
std::optional<StorageBufferAddr> MatchBindlessCbuf(IR::Inst* inst) {
    const IR::Value addr{inst->Arg(0)};
    if (addr.IsImmediate()) {
        return std::nullopt;
    }
    IR::Inst* addr_inst{addr.InstRecursive()};
    if (addr_inst->GetOpcode() == IR::Opcode::IAdd64) {
        if (!addr_inst->Arg(1).IsImmediate() || addr_inst->Arg(0).IsImmediate()) {
            return std::nullopt;
        }
        addr_inst = addr_inst->Arg(0).InstRecursive();
    }
    if (addr_inst->GetOpcode() == IR::Opcode::PackUint2x32) {
        if (addr_inst->Arg(0).IsImmediate()) {
            return std::nullopt;
        }
        addr_inst = addr_inst->Arg(0).InstRecursive();
    }
    if (addr_inst->GetOpcode() != IR::Opcode::CompositeConstructU32x2) {
        return std::nullopt;
    }
    const IR::Value lo_val{addr_inst->Arg(0).Resolve()};
    const IR::Value hi_val{addr_inst->Arg(1).Resolve()};
    if (lo_val.IsImmediate() || hi_val.IsImmediate()) {
        return std::nullopt;
    }
    const IR::Inst* const lo_inst{lo_val.InstRecursive()};
    if (lo_inst->GetOpcode() != IR::Opcode::ShiftLeftLogical32 ||
        !lo_inst->Arg(1).IsImmediate() || lo_inst->Arg(1).U32() != 4) {
        return std::nullopt;
    }
    const auto lo_cbuf = DirectCbufWord(lo_inst->Arg(0));
    if (!lo_cbuf || !Common::IsAligned(lo_cbuf->second, 8U)) {
        return std::nullopt;
    }
    const IR::Inst* const hi_inst{hi_val.InstRecursive()};
    if (hi_inst->GetOpcode() != IR::Opcode::BitwiseOr32) {
        return std::nullopt;
    }
    const auto match_shr28 = [&](const IR::Value& v) -> bool {
        const IR::Value r{v.Resolve()};
        if (r.IsImmediate()) return false;
        const IR::Inst* const n{r.InstRecursive()};
        return n->GetOpcode() == IR::Opcode::ShiftRightLogical32 &&
               n->Arg(1).IsImmediate() && n->Arg(1).U32() == 28 &&
               DirectCbufWord(n->Arg(0)) == lo_cbuf;
    };
    const std::pair<u32, u32> expected_hi{lo_cbuf->first, lo_cbuf->second + 4};
    const auto match_hi_shift = [&](const IR::Value& v) -> bool {
        const IR::Value r{v.Resolve()};
        if (r.IsImmediate()) return false;
        const IR::Inst* const n{r.InstRecursive()};
        // ShiftLeftLogical32(BitwiseAnd32(hi, 0x1fff), 4)
        if (n->GetOpcode() == IR::Opcode::ShiftLeftLogical32 &&
            n->Arg(1).IsImmediate() && n->Arg(1).U32() == 4 && !n->Arg(0).IsImmediate()) {
            const IR::Inst* const masked{n->Arg(0).InstRecursive()};
            if (masked->GetOpcode() != IR::Opcode::BitwiseAnd32) return false;
            if (masked->Arg(1).IsImmediate() && masked->Arg(1).U32() == 0x1fff &&
                DirectCbufWord(masked->Arg(0)) == expected_hi) return true;
            if (masked->Arg(0).IsImmediate() && masked->Arg(0).U32() == 0x1fff &&
                DirectCbufWord(masked->Arg(1)) == expected_hi) return true;
            return false;
        }
        // BitwiseAnd32(ShiftLeftLogical32(hi, 4), 0x1fff0)
        if (n->GetOpcode() == IR::Opcode::BitwiseAnd32) {
            for (u32 side = 0; side < 2; ++side) {
                if (n->Arg(1 - side).IsImmediate() && n->Arg(1 - side).U32() == 0x1fff0 &&
                    !n->Arg(side).IsImmediate()) {
                    const IR::Inst* const shifted{n->Arg(side).InstRecursive()};
                    if (shifted->GetOpcode() == IR::Opcode::ShiftLeftLogical32 &&
                        shifted->Arg(1).IsImmediate() && shifted->Arg(1).U32() == 4 &&
                        DirectCbufWord(shifted->Arg(0)) == expected_hi) {
                        return true;
                    }
                }
            }
        }
        return false;
    };
    const bool matched = (match_hi_shift(hi_inst->Arg(0)) && match_shr28(hi_inst->Arg(1))) ||
                         (match_hi_shift(hi_inst->Arg(1)) && match_shr28(hi_inst->Arg(0)));
    if (!matched) {
        return std::nullopt;
    }
    return StorageBufferAddr{
        .index = lo_cbuf->first,
        .offset = lo_cbuf->second,
        .indirect = ~0U,
        .bindless_cbuf = true,
    };
}
} // Anonymous namespace

namespace {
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
    // Candidates are told apart by the whole address (inventory 7.9.54, 7.9-B9): the constant buffer index, the offset and
    // the table entry. Two buffers with a pointer at the same offset are two candidates, and the five entries of one
    // table are five candidates. The comparison is the type's own, so a field added later cannot be left out.
    const auto add_candidate = [&](const StorageBufferAddr& result) {
        const auto same = [&](const StorageBufferAddr& o) { return o == result; };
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
} // Anonymous namespace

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
    if (native && !IsGlobalMemoryWrite(inst)) {
        if (const auto bindless = MatchBindlessCbuf(&inst)) {
            info.set.insert(*bindless);
            info.to_replace.push_back(StorageInst{
                .storage_buffer = *bindless,
                .inst = &inst,
                .block = &block,
            });
            return;
        }
    }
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
        ++info.tracked_without_bias;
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

} // namespace Shader::Optimization::GlobalMemory

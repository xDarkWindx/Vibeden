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
#include "shader_recompiler/ir_opt/global_memory/address_tracking.h"
#include "shader_recompiler/ir_opt/global_memory/pointer_tables.h"
#include "shader_recompiler/ir_opt/global_memory/store_extent_prover.h"
#include "shader_recompiler/ir_opt/global_memory/storage_info.h"
#include "shader_recompiler/ir_opt/global_memory_opcodes.h"
#include "shader_recompiler/ir_opt/passes.h"
#include "shader_recompiler/storage_write_extent.h"

namespace Shader::Optimization {
// The address tracking, the pointer arrays and tables and the store extent prover are units of their own in
// ir_opt/global_memory/ (docs/architecture-plan.md 12.6.7, R7); the pass below reads their names unqualified.
using namespace GlobalMemory;

namespace {
/// Converts a global memory opcode to its storage buffer equivalent
using GlobalMemory::GlobalToStorage;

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
    if (buffer.bindless_cbuf) {
        // Ampere cx[URn] descriptors store (gpu_va >> 4) in bits [44:0].
        low_cbuf = ir.ShiftLeftLogical(low_cbuf, ir.Imm32(4U));
    }

    // Align the offset base to match the host alignment requirements
    low_cbuf = ir.BitwiseAnd(low_cbuf, ir.Imm32(~(alignment - 1U)));
    return ir.ISub(offset, low_cbuf);
}

/// Replace a global memory load instruction with its storage buffer equivalent
void ReplaceLoad(IR::Block& block, IR::Inst& inst, const IR::U32& storage_index,
                 const IR::U32& offset) {
    const IR::Opcode new_opcode{GlobalToStorage(inst.GetOpcode())};
    const auto it{IR::Block::InstructionList::s_iterator_to(inst)};
    const IR::Value value{
        &*block.PrependNewInst(it, new_opcode, {storage_index, offset}, inst.Flags<u32>())};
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
        inst.GetOpcode() == IR::Opcode::GlobalAtomicCompareExchange32
            ? IR::Value{&*block.PrependNewInst(
                  it, new_opcode, {storage_index, offset, inst.Arg(1), inst.Arg(2)})}
            : IR::Value{&*block.PrependNewInst(it, new_opcode, {storage_index, offset, inst.Arg(1)})}};
    inst.ReplaceUsesWith(value);
}

/// Replace a global memory instruction with its storage buffer equivalent
void Replace(IR::Block& block, IR::Inst& inst, const IR::U32& storage_index,
             const IR::U32& offset) {
    const GlobalMemory::Row* const row{GlobalMemory::Find(inst.GetOpcode())};
    if (row == nullptr) {
        throw InvalidArgument("Invalid global memory opcode {}", inst.GetOpcode());
    }
    switch (row->kind) {
    case GlobalMemory::Kind::Load:
        return ReplaceLoad(block, inst, storage_index, offset);
    case GlobalMemory::Kind::Write:
        return ReplaceWrite(block, inst, storage_index, offset);
    case GlobalMemory::Kind::Atomic:
        return ReplaceAtomic(block, inst, storage_index, offset);
    }
    throw InvalidArgument("Invalid global memory opcode {}", inst.GetOpcode());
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
    BindPhaseTwoCandidates(info, limit, program.info, phase_two && host_info.support_dynamic_pointer_pool);
    // S15-D40: the count goes to the program; the pipeline cache, which has its hash, says it (NoteProgramDegradations).
    program.info.untracked_global_accesses = info.untracked_accesses;
    program.info.untracked_global_no_low_address = info.no_low_address_accesses;
    if (info.tracked_without_bias != 0) {
        program.info.degradations.Record(Degradation::StorageTrackedWithoutBias, info.tracked_without_bias);
    }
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
            .is_bindless_cbuf = storage_buffer.bindless_cbuf,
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
    base.requires_coherent_global_memory |= source.requires_coherent_global_memory;
    base.native_global_bounds |= source.native_global_bounds;
    auto& descriptors = base.storage_buffers_descriptors;
    for (auto& desc : source.storage_buffers_descriptors) {
        auto it{std::ranges::find_if(descriptors, [&desc](const auto& existing) {
            return desc.cbuf_index == existing.cbuf_index &&
                   desc.cbuf_offset == existing.cbuf_offset && desc.count == existing.count &&
                   desc.indirect_offset == existing.indirect_offset &&
                   desc.is_bindless_cbuf == existing.is_bindless_cbuf;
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

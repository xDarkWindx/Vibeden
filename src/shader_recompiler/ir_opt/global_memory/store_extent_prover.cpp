// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <array>
#include <limits>
#include <optional>
#include <unordered_map>

#include "shader_recompiler/ir_opt/global_memory/address_tracking.h"
#include "shader_recompiler/ir_opt/global_memory/store_extent_prover.h"
#include "shader_recompiler/ir_opt/global_memory_opcodes.h"

// Moved without change from global_memory_to_storage_buffer_pass.cpp (docs/architecture-plan.md 12.6.7, R7).
namespace Shader::Optimization::GlobalMemory {
namespace {
/// Bytes a store or an atomic writes from its address.
using GlobalMemory::GlobalWriteWidth;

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
} // Anonymous namespace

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

} // namespace Shader::Optimization::GlobalMemory

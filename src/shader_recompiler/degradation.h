// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <string_view>

#include "common/common_types.h"

// One channel for what the shader translation gives up (docs/architecture-plan.md 12.5 mechanism D and 12.6 R4;
// docs/native-shader-gaps.md S16.16): every path of the IR passes and of the SPIR-V backend that produces a valid module
// that computes something other than the guest program would records one entry of this list in the program's counters
// (Shader::Info::degradations), and the pipeline caches say every nonzero entry once per program, with its hash
// (VideoCommon::NoteProgramDegradations, src/video_core/shader_cache.cpp). Before, each path either wrote its own
// warning, often once per instruction, or said nothing.
//
// Severity, the worst one of a program choosing the level of its line:
//   Image          the image may be wrong: a value is dropped, read as zero or from another place, a store or an
//                  instruction is skipped, or memory is shared without the ordering the guest has
//   Precision      only special values (denormals, signed zero, NaN, infinity), a sampling position inside the pixel or
//                  the width of an arithmetic type differ: precision, or performance, not the shape of the image
//   Informational  a fact about the program that is not a defect by itself, kept to correlate with one (a guard that
//                  only acts past a bound, a value with no write on some path)
//
// A mirrored entry is not counted here: its count is a field of Shader::Info that existed before this list and that
// other code reads (the storage buffer pass's untracked accesses, the undefined values); Shader::DegradationCount
// (shader_info.h) reads that field, and nothing records the entry through Degradations::Record.
//
// Recording costs one increment inside the branch that degrades, at translation time; nothing runs per draw.
namespace Shader {

enum class DegradationSeverity : u8 {
    Informational,
    Precision,
    Image,
};

// X(id, name, severity, mirrored, description). The names are stable: the log line and the info report of the hidden
// dump case (EDEN_NATIVE_INFO_REPORT) print them.
#define SHADER_DEGRADATIONS(X)                                                                                         \
    /* Mirrored fields of Shader::Info (S15-D40, S16.16 H2a, inventory 7.9.46, S16.16 H3). */                          \
    X(UntrackedGlobalAccess, "untracked_global_access", Image, true,                                                   \
      "global access with no storage buffer tracked for it, left to the global memory fallbacks (S15-D40)")            \
    X(UntrackedGlobalNoLowAddress, "untracked_global_no_low_address", Image, true,                                     \
      "global access whose low address word was not found, left to the global memory fallbacks (S16.16 H2a)")          \
    X(StorageCandidateDropped, "storage_candidate_dropped", Image, true,                                               \
      "pointer array slot or table entry left out at the stage's storage buffer limit (inventory 7.9.46)")             \
    X(UndeclaredDynamicPointerLeaf, "undeclared_dynamic_pointer_leaf", Image, true,                                    \
      "dynamic pointer leaf of a global access that no storage buffer descriptor covers (inventory 7.9.46)")           \
    X(UndefinedU32, "undefined_u32", Informational, true,                                                              \
      "register value with no write on some path, emitted as OpUndef (S16.16 H3, S16.18)")                             \
    X(UndefinedU1, "undefined_u1", Informational, true,                                                                \
      "predicate or flag with no write on some path, emitted as OpUndef (S16.16 H3, S16.18)")                          \
    /* Maxwell frontend (the translation of each instruction, also of the lowered native programs). */                \
    X(MaskedMoveSkipped, "masked_move_skipped", Image, false,                                                          \
      "MOV with a lane mask other than 0xf and 0x1 skipped: the destination keeps its old value (S16.16 M-10)")       \
    X(VoteVtgSkipped, "vote_vtg_skipped", Image, false,                                                                \
      "VOTE of a vertex, tessellation or geometry program translated to nothing (S16.16 M-10)")                        \
    X(LocalStoreOutOfBoundsDropped, "local_store_out_of_bounds_dropped", Image, false,                                 \
      "local memory store at an immediate offset past the program's local memory size dropped")                        \
    X(SpecialRegisterAffinityZero, "special_register_affinity_zero", Informational, false,                             \
      "SR_AFFINITY read as zero, the value the hardware returns by default")                                           \
    X(SpecialRegisterUnknownZero, "special_register_unknown_zero", Image, false,                                       \
      "special register the translation does not know read as zero")                                                  \
    X(SwizzledAddNdvIgnored, "swizzled_add_ndv_ignored", Image, false,                                                 \
      "FSWZADD with the NDV mode bit translated as without it")                                                        \
    X(ActiveMaskInstructionSkipped, "active_mask_instruction_skipped", Image, false,                                   \
      "SAM or RAM (set or restore the active mask) translated to nothing")                                             \
    X(FlowTestFcsmTrFalse, "flow_test_fcsm_tr_false", Image, false,                                                    \
      "FCSM_TR condition code test read as false (CSET, CSETP, a branch condition)")                                   \
    X(DemoteCombinationSkipped, "demote_combination_skipped", Image, false,                                            \
      "demotes of a program with more than one return not combined, although the host needs the demote reorder")       \
    /* IR passes. */                                                                                                   \
    X(StorageTrackedWithoutBias, "storage_tracked_without_bias", Informational, false,                                 \
      "global access bound to a storage buffer found only by tracking without the address bias")                      \
    X(ConditionalBarrierRemoved, "conditional_barrier_removed", Image, false,                                          \
      "barrier inside conditional control flow removed, the host does not support it there")                          \
    X(TextureArrayCapped, "texture_array_capped", Image, false,                                                        \
      "dynamic texture array cut to the host's descriptor limit; an index past it reads the last element (S16.16 M-4)") \
    X(DynamicTextureIndexClamped, "dynamic_texture_index_clamped", Informational, false,                               \
      "dynamic texture index clamped to the array or table: an index past it reads the last element (S13.43 item 1)")  \
    X(Fp64LoweredToFp32, "fp64_lowered_to_fp32", Precision, false,                                                     \
      "64-bit float instruction computed in 32 bits, the host has no float64")                                         \
    X(Fp16LoweredToFp32, "fp16_lowered_to_fp32", Precision, false,                                                     \
      "16-bit float instruction computed in 32 bits, the host has no float16")                                         \
    X(Int64LoweredToInt32, "int64_lowered_to_int32", Precision, false,                                                 \
      "64-bit integer instruction rewritten on 32-bit halves, the host has no int64")                                  \
    X(MeshHeaderLineWithoutOutput, "mesh_header_line_without_output", Informational, false,                            \
      "mesh header line kept in the layout without an output, as the reference does (S15-D23)")                       \
    /* SPIR-V backend. */                                                                                              \
    X(LoopSafetyGuard, "loop_safety_guard", Informational, false,                                                      \
      "loop guarded by the safety counter: it exits after 8192 iterations summed over its entries (S16.16 H1)")        \
    X(SignedZeroInfNanNotPreserved, "signed_zero_inf_nan_not_preserved", Precision, false,                             \
      "fp16 program on a host with broken fp16 float controls: no SignedZeroInfNanPreserve mode at any width "        \
      "(S16.16 M-1)")                                                                                                  \
    X(Fp16DenormModeSkipped, "fp16_denorm_mode_skipped", Precision, false,                                             \
      "fp16 denormal mode of the program not declared: the host has no separate or no working fp16 float controls")    \
    X(Fp32DenormFlushAndPreserve, "fp32_denorm_flush_and_preserve", Precision, false,                                  \
      "fp32 denormals flushed and preserved in one program: no fp32 denormal mode declared (S16.16 M-12)")             \
    X(Fp32DenormPreserveUnsupported, "fp32_denorm_preserve_unsupported", Precision, false,                             \
      "fp32 denormals preserved by the program, not supported by the host")                                            \
    X(Fp16DenormFlushAndPreserve, "fp16_denorm_flush_and_preserve", Precision, false,                                  \
      "fp16 denormals flushed and preserved in one program: no fp16 denormal mode declared (S16.16 M-12)")             \
    X(Fp16DenormPreserveUnsupported, "fp16_denorm_preserve_unsupported", Precision, false,                             \
      "fp16 denormals preserved by the program, not supported by the host")                                            \
    X(CentroidPositionWAtCenter, "centroid_position_w_at_center", Precision, false,                                    \
      "centroid read of the fragment's position W taken at the fragment center")                                       \
    X(CentroidBuiltinAtCenter, "centroid_builtin_at_center", Precision, false,                                         \
      "centroid read of another fragment builtin taken at the fragment center")                                        \
    X(SingleLaneSubgroupForm, "single_lane_subgroup_form", Image, false,                                               \
      "lane operation in a stage without subgroup operations, emitted as if the invocation were alone (S16.16 M-2)")   \
    X(BarrierWithoutDeviceMemory, "barrier_without_device_memory", Informational, false,                               \
      "workgroup barrier of a program that writes storage buffers or images, with workgroup memory semantics only "    \
      "(S16.16 M-3); informational since R5: the reference emits the same barrier for every program of the dump "      \
      "archive, and the two instruction forms it orders device memory for are refused here and absent from the "       \
      "archive (S16.41), so as an image entry it would mark every game session")                                       \
    X(TextureOffsetDropped, "texture_offset_dropped", Image, false,                                                    \
      "texture offset that is not constant dropped where the operation takes only constant offsets (S16.16 M-7)")      \
    X(GatherOffsetsIgnored, "gather_offsets_ignored", Image, false,                                                    \
      "per-texel gather offsets that are not all immediate ignored (S16.16 M-7)")                                      \
    X(ImplicitLodBiasDropped, "implicit_lod_bias_dropped", Image, false,                                               \
      "LOD bias of an implicit-LOD sample outside the fragment stage dropped (LOD 0) (S16.16 M-8)")                    \
    X(IndexedAttributeAccess, "indexed_attribute_access", Informational, false,                                        \
      "indexed attribute load or store: an index that matches no declared attribute reads 0.0 or drops the store "     \
      "(S16.16 M-9)")                                                                                                  \
    X(GlobalMemoryWithoutInt64, "global_memory_without_int64", Image, false,                                           \
      "global memory access on a host without int64: a load reads zero, a store is dropped")                           \
    X(AtomicWithoutDescriptorAliasing, "atomic_without_descriptor_aliasing", Image, false,                             \
      "64-bit storage atomic on a host without descriptor aliasing: it returns zero and does not write")               \
    X(Atomic64NotAtomic, "atomic64_not_atomic", Image, false,                                                          \
      "64-bit atomic on a host without int64 atomics, emitted as a load and a store that are not atomic")              \
    X(TypelessImageReadNull, "typeless_image_read_null", Image, false,                                                 \
      "image read without a format on a host that cannot read without one: it reads zero")                             \
    X(NonUniformDecorationOmitted, "non_uniform_decoration_omitted", Image, false,                                     \
      "dynamic descriptor index without the NonUniform decoration, the host does not support it for that kind")        \
    X(DemoteAsKill, "demote_as_kill", Image, false,                                                                    \
      "demote to helper invocation emitted as a kill: later derivatives of the quad lose the invocation")              \
    X(ClipDistanceStoreDropped, "clip_distance_store_dropped", Image, false,                                            \
      "clip distance store past the host's user clip distances dropped")                                               \
    X(LayerStoreDropped, "layer_store_dropped", Image, false,                                                          \
      "layer store outside the geometry stage dropped, the host cannot write it there")                                \
    X(ViewportIndexStoreDropped, "viewport_index_store_dropped", Image, false,                                         \
      "viewport index store dropped, the host has no multi viewport or cannot write it in this stage")                 \
    X(ViewportMaskStoreDropped, "viewport_mask_store_dropped", Image, false,                                           \
      "viewport mask store dropped, the host has no viewport mask")                                                    \
    X(GeometryPassthroughUnsupported, "geometry_passthrough_unsupported", Image, false,                                \
      "geometry passthrough program on a host without passthrough: emitted without it")                                \
    X(GeometryStreamNotImmediate, "geometry_stream_not_immediate", Image, false,                                       \
      "geometry vertex or primitive with a stream that is not immediate, emitted to stream 0")                         \
    X(SystemValueStubbed, "system_value_stubbed", Image, false,                                                        \
      "system value the backend does not have, read as a fixed constant (invocation info outside tessellation and "     \
      "geometry, W scale factors)")                                                                                    \
    X(UnknownCase, "unknown_case", Image, false,                                                                       \
      "a default of a switch that names every case was reached: an enum value the backend does not know")

enum class Degradation : u32 {
#define SHADER_DEGRADATION_ENUM(id, name, severity, mirrored, description) id,
    SHADER_DEGRADATIONS(SHADER_DEGRADATION_ENUM)
#undef SHADER_DEGRADATION_ENUM
};

struct DegradationEntry {
    Degradation id;
    std::string_view name;
    DegradationSeverity severity;
    bool mirrored; ///< the count is a field of Shader::Info (DegradationCount), never recorded here
    std::string_view description;
};

inline constexpr std::array DEGRADATIONS{
#define SHADER_DEGRADATION_ROW(id, name, severity, mirrored, description)                                              \
    DegradationEntry{Degradation::id, name, DegradationSeverity::severity, mirrored, description},
    SHADER_DEGRADATIONS(SHADER_DEGRADATION_ROW)
#undef SHADER_DEGRADATION_ROW
};

inline constexpr size_t NUM_DEGRADATIONS = DEGRADATIONS.size();

[[nodiscard]] constexpr const DegradationEntry& EntryOf(Degradation id) noexcept {
    return DEGRADATIONS[static_cast<size_t>(id)];
}

[[nodiscard]] constexpr std::string_view SeverityName(DegradationSeverity severity) noexcept {
    switch (severity) {
    case DegradationSeverity::Informational:
        return "informational";
    case DegradationSeverity::Precision:
        return "precision";
    case DegradationSeverity::Image:
        return "image";
    }
    return "unknown";
}

namespace DegradationDetail {
constexpr bool ListIsConsistent() {
    for (size_t index = 0; index < NUM_DEGRADATIONS; ++index) {
        const DegradationEntry& entry = DEGRADATIONS[index];
        // The table is in enum order (EntryOf indexes it), every entry has a name and a description, and no name repeats.
        if (static_cast<size_t>(entry.id) != index || entry.name.empty() || entry.description.empty()) {
            return false;
        }
        for (const char c : entry.name) {
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) {
                return false;
            }
        }
        for (size_t other = 0; other < index; ++other) {
            if (DEGRADATIONS[other].name == entry.name) {
                return false;
            }
        }
    }
    return true;
}
} // namespace DegradationDetail
static_assert(DegradationDetail::ListIsConsistent(),
              "every degradation needs a lower_snake_case name of its own and a description, in enum order");

/// The degradations of one program that are recorded here (the mirrored entries stay zero).
struct Degradations {
    std::array<u32, NUM_DEGRADATIONS> counts{};

    void Record(Degradation id, u32 times = 1) noexcept {
        counts[static_cast<size_t>(id)] += times;
    }

    [[nodiscard]] u32 Count(Degradation id) const noexcept {
        return counts[static_cast<size_t>(id)];
    }

    /// The second program's counts added (the VertexB program merged into its VertexA).
    void Join(const Degradations& other) noexcept {
        for (size_t index = 0; index < NUM_DEGRADATIONS; ++index) {
            counts[index] += other.counts[index];
        }
    }
};

} // namespace Shader

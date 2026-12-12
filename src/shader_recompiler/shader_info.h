// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <vector>
#include <bitset>
#include <map>
#include <optional>
#include <string>

#include "common/common_types.h"
#include "shader_recompiler/degradation.h"
#include "shader_recompiler/frontend/ir/type.h"
#include "shader_recompiler/storage_write_extent.h"
#include "shader_recompiler/varying_state.h"

#include <boost/container/small_vector.hpp>
#include <boost/container/static_vector.hpp>

namespace Shader {

enum class ReplaceConstant : u32 {
    BaseInstance,
    BaseVertex,
    DrawID,
};

enum class TextureType : u32 {
    Color1D,
    ColorArray1D,
    Color2D,
    ColorArray2D,
    Color3D,
    ColorCube,
    ColorArrayCube,
    Buffer,
    Color2DRect,
};
constexpr u32 NUM_TEXTURE_TYPES = 9;

enum class TexturePixelFormat {
    A8B8G8R8_UNORM,
    A8B8G8R8_SNORM,
    A8B8G8R8_SINT,
    A8B8G8R8_UINT,
    R5G6B5_UNORM,
    B5G6R5_UNORM,
    A1R5G5B5_UNORM,
    A2B10G10R10_UNORM,
    A2B10G10R10_UINT,
    A2R10G10B10_UNORM,
    A1B5G5R5_UNORM,
    A5B5G5R1_UNORM,
    R8_UNORM,
    R8_SNORM,
    R8_SINT,
    R8_UINT,
    R16G16B16A16_FLOAT,
    R16G16B16A16_UNORM,
    R16G16B16A16_SNORM,
    R16G16B16A16_SINT,
    R16G16B16A16_UINT,
    B10G11R11_FLOAT,
    R32G32B32A32_UINT,
    BC1_RGBA_UNORM,
    BC2_UNORM,
    BC3_UNORM,
    BC4_UNORM,
    BC4_SNORM,
    BC5_UNORM,
    BC5_SNORM,
    BC7_UNORM,
    BC6H_UFLOAT,
    BC6H_SFLOAT,
    ASTC_2D_4X4_UNORM,
    B8G8R8A8_UNORM,
    R32G32B32A32_FLOAT,
    R32G32B32A32_SINT,
    R32G32_FLOAT,
    R32G32_SINT,
    R32_FLOAT,
    R16_FLOAT,
    R16_UNORM,
    R16_SNORM,
    R16_UINT,
    R16_SINT,
    R16G16_UNORM,
    R16G16_FLOAT,
    R16G16_UINT,
    R16G16_SINT,
    R16G16_SNORM,
    R32G32B32_FLOAT,
    A8B8G8R8_SRGB,
    R8G8_UNORM,
    R8G8_SNORM,
    R8G8_SINT,
    R8G8_UINT,
    R32G32_UINT,
    R16G16B16X16_FLOAT,
    R32_UINT,
    R32_SINT,
    ASTC_2D_8X8_UNORM,
    ASTC_2D_8X5_UNORM,
    ASTC_2D_5X4_UNORM,
    B8G8R8A8_SRGB,
    BC1_RGBA_SRGB,
    BC2_SRGB,
    BC3_SRGB,
    BC7_SRGB,
    A4B4G4R4_UNORM,
    G4R4_UNORM,
    ASTC_2D_4X4_SRGB,
    ASTC_2D_8X8_SRGB,
    ASTC_2D_8X5_SRGB,
    ASTC_2D_5X4_SRGB,
    ASTC_2D_5X5_UNORM,
    ASTC_2D_5X5_SRGB,
    ASTC_2D_10X8_UNORM,
    ASTC_2D_10X8_SRGB,
    ASTC_2D_6X6_UNORM,
    ASTC_2D_6X6_SRGB,
    ASTC_2D_10X6_UNORM,
    ASTC_2D_10X6_SRGB,
    ASTC_2D_10X5_UNORM,
    ASTC_2D_10X5_SRGB,
    ASTC_2D_10X10_UNORM,
    ASTC_2D_10X10_SRGB,
    ASTC_2D_12X10_UNORM,
    ASTC_2D_12X10_SRGB,
    ASTC_2D_12X12_UNORM,
    ASTC_2D_12X12_SRGB,
    ASTC_2D_8X6_UNORM,
    ASTC_2D_8X6_SRGB,
    ASTC_2D_6X5_UNORM,
    ASTC_2D_6X5_SRGB,
    E5B9G9R9_FLOAT,
    D32_FLOAT,
    D16_UNORM,
    X8_D24_UNORM,
    S8_UINT,
    D24_UNORM_S8_UINT,
    S8_UINT_D24_UNORM,
    D32_FLOAT_S8_UINT,
};

enum class ImageFormat : u32 {
    Typeless,
    R8_UINT,
    R8_SINT,
    R16_UINT,
    R16_SINT,
    R32_UINT,
    R32G32_UINT,
    R32G32B32A32_UINT,
    R64_UINT,
};

enum class Interpolation {
    Smooth,
    Flat,
    NoPerspective,
};

struct ConstantBufferDescriptor {
    u32 index;
    u32 count;

    auto operator<=>(const ConstantBufferDescriptor&) const = default;
};

struct StorageBufferDescriptor {
    u32 cbuf_index;
    u32 cbuf_offset;
    u32 count;
    bool is_written;
    /// Inventory 7.9.26: how far the program's stores reach behind the pointer, why that is or is not known, and for
    /// NotAffine the first opcode the proof refused (zero otherwise). Decided by GlobalMemoryToStorageBufferPass.
    StorageWriteExtent write_extent{};
    StorageWriteProof write_proof{StorageWriteProof::NotWritten};
    u32 write_proof_detail{};
    /// Inventory 7.9.42 (M17 phase 1; zortos293/lichii 87d84d5, the field of Frizti/Fritchii 8262db06fc): with a value
    /// other than ~0U the buffer pointer is not the constant buffer word at cbuf_index:cbuf_offset (the "holder") but
    /// the word `indirect_offset` bytes past where the holder points, a table of pointers. The binding reads both from
    /// guest memory (VideoCommon::ResolveTableEntry); the SPIR-V backend reads the entry through the holder's buffer.
    u32 indirect_offset{~0U};
    /// Ampere bindless constant buffer cx[URn][offset]: the 64-bit cbuf slot packs
    /// (gpu_va >> 4) in bits [44:0] and (size_bytes >> 4) in bits [63:45].
    bool is_bindless_cbuf{};

    auto operator<=>(const StorageBufferDescriptor&) const = default;
};

/// A dynamically indexed constant-buffer pointer array (`cbuf[index][base + k * stride]`) resolved at dispatch time
/// into a runtime-coalesced pool of contiguous storage buffer bindings with exact `[base, end)` metadata.
struct DynamicPointerArray {
    u32 cbuf_index{};
    u32 base_offset{};
    u32 stride{};
    u32 indirect_offset{~0U};
    bool is_written{};

    auto operator<=>(const DynamicPointerArray&) const = default;
};

struct TextureBufferDescriptor {
    bool has_secondary;
    u32 cbuf_index;
    u32 cbuf_offset;
    u32 shift_left;
    u32 secondary_cbuf_index;
    u32 secondary_cbuf_offset;
    u32 secondary_shift_left;
    u32 count;
    u32 size_shift;

    auto operator<=>(const TextureBufferDescriptor&) const = default;
};
using TextureBufferDescriptors = boost::container::small_vector<TextureBufferDescriptor, 6>;

struct ImageBufferDescriptor {
    ImageFormat format;
    bool is_written;
    bool is_read;
    bool is_integer;
    u32 cbuf_index;
    u32 cbuf_offset;
    u32 count;
    u32 size_shift;

    auto operator<=>(const ImageBufferDescriptor&) const = default;
};
using ImageBufferDescriptors = boost::container::small_vector<ImageBufferDescriptor, 2>;

struct BufferTextureExclusion {
    u32 offset{};
    u32 mask{};
    u32 value{};
    bool not_equal{};

    bool Matches(u32 word) const { return mask && (((word & mask) != value) == not_equal); }
    auto operator<=>(const BufferTextureExclusion&) const = default;
};

struct BufferTextureSource {
    u32 offset{};
    u32 stride{};
    u32 size{};
    bool enabled{};
    bool width_query{};
    std::array<BufferTextureExclusion, 4> exclusions{};
    /// Optional word transform applied to a loaded handle before splitting into (TIC, TSC):
    /// max(raw & handle_and_mask, handle_umin) | handle_or_bits.
    u32 handle_and_mask{0xffffffffu};
    u32 handle_umin{};
    u32 handle_or_bits{};

    [[nodiscard]] constexpr u32 TransformHandle(u32 raw) const noexcept {
        const u32 masked = raw & handle_and_mask;
        return (masked > handle_umin ? masked : handle_umin) | handle_or_bits;
    }

    auto operator<=>(const BufferTextureSource&) const = default;
};

struct TextureDescriptor {
    TextureType type;
    bool is_depth;
    bool is_multisample;
    bool is_integer;
    bool has_secondary;
    u32 cbuf_index;
    u32 cbuf_offset;
    u32 shift_left;
    u32 secondary_cbuf_index;
    u32 secondary_cbuf_offset;
    u32 secondary_shift_left;
    u32 count;
    u32 size_shift;

    BufferTextureSource buffer_source{};
    /// Index in Info::index_programs when the descriptor is one element whose record is read for each draw from the
    /// buffer-backed table (the index is the same for the whole draw, docs/native-shader-gaps.md S13.28), ~0 for a table.
    u32 index_program{~0U};

    auto operator<=>(const TextureDescriptor&) const = default;
};
using TextureDescriptors = boost::container::small_vector<TextureDescriptor, 12>;

struct ImageDescriptor {
    TextureType type;
    ImageFormat format;
    bool is_written;
    bool is_read;
    bool is_integer;
    bool is_byte_addressed{};
    u32 cbuf_index;
    u32 cbuf_offset;
    u32 count;
    u32 size_shift;

    auto operator<=>(const ImageDescriptor&) const = default;
};
using ImageDescriptors = boost::container::small_vector<ImageDescriptor, 4>;

/// Switch 2 task and mesh programs (B4, docs/native-shader-gaps.md S15.44 and S15.48), as Frizti/Fritchii
/// fritchii-v5.8.4 (4f5c531) reads them: the sizes the mesh registers set and, for a mesh program, the attribute
/// (IR::Attribute index) held by each 128-byte line of a 32-element group of the stage buffer: the per-vertex lines
/// from the program's output map, the per-primitive lines from the primitive header bound with it, in attribute order.
/// The line layout is canonical: pruning outputs (P1) never changes it.
struct MeshInfo {
    u32 payload_words{}; ///< Task output region / mesh input region, in 32-bit words
    u32 max_vertices{};
    u32 max_primitives{};
    u32 topology{}; ///< SET_MESH_SHADER_A output topology (0 = points, 1 = lines, 4 = triangles)
    boost::container::static_vector<u32, 136> vertex_lines;
    boost::container::static_vector<u32, 136> primitive_lines;
    /// S15-D23: lines kept in the layout without an output (PrimitiveId, layer or viewport per vertex; point size or
    /// position per primitive), as the reference does; recorded as a degradation of the program (R4).
    u32 dropped_lines{};

    /// Vertex indices per primitive, which is also its byte count in the map region.
    [[nodiscard]] u32 PrimitiveVertices() const noexcept {
        return topology == 0 ? 1 : topology == 1 ? 2 : 3;
    }

    /// What the SPIR-V emission did with the program, for the [Mesh] line (S15.44 P1, P2 and P4). Written by
    /// EmitSPIRV; zero before it.
    struct EmitStats {
        u32 written_lines{};    ///< vertex and primitive lines the headers name
        u32 declared_lines{};   ///< of them, the lines the module declares and copies (P1)
        u32 constant_clamps{};  ///< stage buffer accesses with a constant address past their region, clamped (S15-D20)
        u32 workgroup_bytes{};  ///< workgroup memory of the stage buffer regions and the program (P4)
        u32 payload_bytes{};    ///< task payload (task output, mesh input)
        u32 vertex_locations{};    ///< per-vertex output variables declared (S15-B6, output memory)
        u32 primitive_locations{}; ///< per-primitive output variables declared, primitive indices excluded
    } emit_stats;
};

struct Info {
    static constexpr size_t MAX_INDIRECT_CBUFS{14};
    static constexpr size_t MAX_CBUFS{32};
    /// Inventory 7.9.46 (M17 phase 2): the storage buffers a compute program may have (the host may allow fewer,
    /// HostTranslateInfo::max_compute_storage_buffers); graphics programs keep MAX_GRAPHICS_SSBOS.
    static constexpr size_t MAX_SSBOS{128};
    static constexpr u32 MAX_DYNAMIC_STORAGE_POOL_SLOTS{32};
    static constexpr size_t MAX_GRAPHICS_SSBOS{32};

    bool is_task{}; ///< Switch 2 task program (Stage::Task, B4)
    bool is_mesh{}; ///< Switch 2 mesh program (Stage::Mesh, B4)
    bool uses_workgroup_id{};
    bool uses_local_invocation_id{};
    bool uses_invocation_id{};
    bool uses_invocation_info{};
    bool uses_sample_id{};
    bool uses_is_helper_invocation{};
    bool uses_subgroup_invocation_id{};
    bool uses_subgroup_shuffles{};
    bool uses_quad_shuffles{};
    bool requires_coherent_global_memory{};
    bool requires_coherent_image_memory{};
    std::array<bool, 30> uses_patches{};

    std::array<Interpolation, 32> interpolation{};
    VaryingState loads;
    VaryingState stores;
    VaryingState passthrough;

    std::map<IR::Attribute, IR::Attribute> legacy_stores_mapping;

    bool loads_indexed_attributes{};

    std::array<bool, 8> stores_frag_color{};
    bool stores_sample_mask{};
    bool stores_frag_depth{};

    bool loads_tess_level_outer{};
    bool loads_tess_level_inner{};
    bool stores_tess_level_outer{};
    bool stores_tess_level_inner{};

    bool stores_indexed_attributes{};

    bool stores_global_memory{};
    bool uses_local_memory{};

    bool uses_fp16{};
    bool uses_fp64{};
    bool uses_fp16_denorms_flush{};
    bool uses_fp16_denorms_preserve{};
    bool uses_fp32_denorms_flush{};
    bool uses_fp32_denorms_preserve{};
    bool uses_int8{};
    bool uses_int16{};
    bool uses_int64{};
    bool uses_image_1d{};
    bool uses_sampled_1d{};
    bool uses_sparse_residency{};
    bool uses_demote_to_helper_invocation{};
    bool uses_subgroup_vote{};
    bool uses_subgroup_mask{};
    bool uses_fswzadd{};
    bool uses_derivatives{};
    bool uses_typeless_image_reads{};
    bool uses_typeless_image_writes{};
    bool uses_image_buffers{};
    bool uses_shared_increment{};
    bool uses_shared_decrement{};
    bool uses_global_increment{};
    bool uses_global_decrement{};
    bool uses_atomic_f32_add{};
    bool uses_atomic_f16x2_add{};
    bool uses_atomic_f16x2_min{};
    bool uses_atomic_f16x2_max{};
    bool uses_atomic_f32x2_add{};
    bool uses_atomic_f32x2_min{};
    bool uses_atomic_f32x2_max{};
    bool uses_atomic_s32_min{};
    bool uses_atomic_s32_max{};
    bool uses_int64_bit_atomics{};
    bool uses_global_memory{};
    /// Global accesses no storage buffer was tracked for: they keep the global memory fallbacks. The pipeline caches
    /// say it with the program's hash (S15-D40).
    u32 untracked_global_accesses{};
    /// Global accesses whose low address word could not be found, so no storage buffer was looked for: they keep the
    /// global memory fallbacks too. Said in the same S15-D40 line, apart (docs/native-shader-gaps.md S16.16, H2a).
    u32 untracked_global_no_low_address{};
    /// Inventory 7.9.46 (M17 phase 2): pointer array slots and table entries (and table holders past the eighth) of a
    /// native compute program left out because the stage's storage buffer limit was reached. Said with the two above.
    u32 storage_candidates_dropped{};
    /// Dynamic pointer leaves of a native program's global accesses (a constant buffer word read at a computed offset
    /// or index, or a pointer loaded from memory that is not a phase 1 table entry) that no storage buffer descriptor
    /// covers. Said with the two above.
    u32 undeclared_dynamic_pointer_leaves{};
    /// Undefined values left in the program after the optimization passes (CollectShaderInfoPass): a register (U32) or a
    /// predicate or flag (U1) read before any write, which the SPIR-V backend emits as OpUndef. Counted for every
    /// program; the pipeline caches say it for native programs only (docs/native-shader-gaps.md S16.16, H3).
    u32 undefined_u1_values{};
    u32 undefined_u32_values{};
    /// R4 (docs/architecture-plan.md 12.6): what the translation gave up in this program, counted by the IR passes and
    /// the SPIR-V backend (degradation.h). The six fields above are mirrored entries of the same list; read every
    /// entry through DegradationCount.
    Degradations degradations;
    /// Native global accesses whose pointer is chosen at run time: every storage buffer descriptor
    /// is a candidate and its bound length (not an NVN size word) limits the range.
    bool native_global_bounds{};
    bool uses_global_atomics{};
    bool uses_global_subword_write{};
    bool uses_atomic_image_u32{};
    bool uses_atomic_image_u64{};
    static constexpr u32 BINDLESS_HEAP_SET = 1;
    static constexpr u32 BINDLESS_SAMPLER_COUNT = 4096;
    static constexpr u32 BINDLESS_TEXTURE_COUNT = 32768;
    static constexpr u32 BINDLESS_TEXTURE_BINDINGS = 7;

    bool uses_bindless_texture_heap{};
    u32 bindless_heap_types_mask{};
    bool uses_bindless_heap_samplers{};

    bool uses_shadow_lod{};
    bool uses_rescaling_uniform{};
    bool uses_cbuf_indirect{};
    bool uses_render_area{};

    IR::Type used_constant_buffer_types{};
    IR::Type used_storage_buffer_types{};
    IR::Type used_indirect_cbuf_types{};

    u32 constant_buffer_mask{};
    std::array<u32, MAX_CBUFS> constant_buffer_used_sizes{};
    u32 nvn_buffer_base{};
    std::bitset<16> nvn_buffer_used{};

    bool requires_layer_emulation{};
    IR::Attribute emulated_layer{};

    u32 used_clip_distances{};

    boost::container::static_vector<ConstantBufferDescriptor, MAX_CBUFS>
        constant_buffer_descriptors;
    boost::container::static_vector<StorageBufferDescriptor, MAX_SSBOS> storage_buffers_descriptors;
    boost::container::small_vector<DynamicPointerArray, 8> dynamic_pointer_arrays;
    /// Number of runtime-coalesced SSBO slots appended after storage_buffers_descriptors (0 when unused).
    /// When non-zero, one metadata UBO holding `{u64 base, u64 end}[dynamic_storage_pool_size]` is bound
    /// immediately after constant_buffer_descriptors.
    u32 dynamic_storage_pool_size{};
    TextureBufferDescriptors texture_buffer_descriptors;
    ImageBufferDescriptors image_buffer_descriptors;
    TextureDescriptors texture_descriptors;
    /// The record index of buffer-backed texture handles that are one element per draw (see index_program.h), without
    /// repeats; TextureDescriptor::index_program names one.
    std::vector<std::vector<u32>> index_programs;
    ImageDescriptors image_descriptors;
};

/// The count of one degradation of a program: the mirrored entries read their field of Info, the others the counters.
[[nodiscard]] inline u32 DegradationCount(const Info& info, Degradation id) noexcept {
    switch (id) {
    case Degradation::UntrackedGlobalAccess:
        return info.untracked_global_accesses;
    case Degradation::UntrackedGlobalNoLowAddress:
        return info.untracked_global_no_low_address;
    case Degradation::StorageCandidateDropped:
        return info.storage_candidates_dropped;
    case Degradation::UndeclaredDynamicPointerLeaf:
        return info.undeclared_dynamic_pointer_leaves;
    case Degradation::UndefinedU32:
        return info.undefined_u32_values;
    case Degradation::UndefinedU1:
        return info.undefined_u1_values;
    default:
        return info.degradations.Count(id);
    }
}

/// Whether an entry is said for a program: the undefined values (S16.16 H3) only for a native one, as before R4 (S16.18).
[[nodiscard]] inline bool DegradationSaidFor(Degradation id, bool native) noexcept {
    return native || (id != Degradation::UndefinedU32 && id != Degradation::UndefinedU1);
}

/// The worst severity among the entries said for the program, or nothing when none is.
[[nodiscard]] inline std::optional<DegradationSeverity> WorstDegradation(const Info& info, bool native) noexcept {
    std::optional<DegradationSeverity> worst;
    for (const DegradationEntry& entry : DEGRADATIONS) {
        if (DegradationSaidFor(entry.id, native) && DegradationCount(info, entry.id) != 0 &&
            (!worst || entry.severity > *worst)) {
            worst = entry.severity;
        }
    }
    return worst;
}

/// " name=count" for every entry said for the program, in list order (the text of NoteProgramDegradations).
[[nodiscard]] inline std::string DegradationList(const Info& info, bool native) {
    std::string list;
    for (const DegradationEntry& entry : DEGRADATIONS) {
        const u32 count{DegradationSaidFor(entry.id, native) ? DegradationCount(info, entry.id) : 0U};
        if (count != 0) {
            list += ' ';
            list += entry.name;
            list += '=';
            list += std::to_string(count);
        }
    }
    return list;
}

template <typename Descriptors>
u32 NumDescriptors(const Descriptors& descriptors) {
    u32 num{};
    for (const auto& desc : descriptors) {
        num += desc.count;
    }
    return num;
}

} // namespace Shader

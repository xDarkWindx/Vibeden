// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/critical-path-study.md 10.65.2 (OCCL_LEAN as the experiment occl_lean=off|dry|verify|on): the pure parts. A draw
// that writes no colour and whose pixel program can change nothing but its colour outputs has the depth, stencil and
// counted samples of the same pipeline without a pixel program (Vulkan: with no fragment shader the per-fragment tests
// and the occlusion count run on the rasterized coverage and depth). E then fills and posts that "sibling" (the key with
// the pixel program hash 0): its fill, CaptureHandles and R's configure skip the pixel stage. Port of
// xDarkWindx/xFritchx fritchii_occl_lean.h and vk_pipeline_cache.cpp (ClassifyOcclPipeline, OcclVertexSideSame,
// OcclLeanPipeline, FindOrMakeOcclSibling), as a policy, with three changes: the registers come in as plain facts, the
// alpha-to-one bit also refuses (vk_rasterizer.cpp UpdateAlphaToOneEnable is dirtied by the register only, so a sibling
// with no colour 0 output would leave it off for the next full draw), and the line's counters are monotonic (E the one
// writer, the report takes differences: nothing is lost to a reset racing an increment).
// No Vulkan, no engine type: PipelineCache::OcclLeanPipeline feeds these; src/tests/video_core/occl_lean.cpp
// (tools/policy-harness) runs this header.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

#include "shader_recompiler/shader_info.h"
#include "video_core/shader_build_stats.h"

namespace VideoCommon::OcclLean {

/// In the order of the policy's modes (core/policy_registry.h, kOcclLeanModes).
enum class Mode : std::uint8_t { Off = 0, Dry = 1, Verify = 2, On = 3 };

/// The mode as the policy spells it, for the log and the statistics line.
[[nodiscard]] constexpr const char* Name(Mode mode) noexcept {
    switch (mode) {
    case Mode::Dry:
        return "dry";
    case Mode::Verify:
        return "verify";
    case Mode::On:
        return "on";
    case Mode::Off:
        break;
    }
    return "off";
}

/// Why a colour-off draw keeps its full pipeline (Lean: it may take the sibling).
enum class PipelineClass : std::uint8_t {
    Lean,          ///< the pixel program can change nothing: the sibling may draw
    NoPixel,       ///< no pixel program already
    Mesh,          ///< task or mesh pipeline
    KeyState,      ///< the key's alpha test is not Always (emulated in the pixel program), or dual source blending
    Discards,      ///< demote to helper (discard)
    DepthOrMask,   ///< writes depth or the sample mask
    Stores,        ///< a storage, image or global write, or an atomic
    VertexDiffers, ///< the sibling's vertex side differs from the full pipeline's (refused for the session)
    Failed,        ///< the sibling did not translate or build (refused for the session)
    Count,
};
inline constexpr std::size_t kClasses = static_cast<std::size_t>(PipelineClass::Count);
inline constexpr std::array<const char*, kClasses> kClassNames{
    "lean", "no pixel", "mesh", "key state", "discards", "depth or mask", "stores", "vertex differs", "failed"};

/// Maxwell3D::Regs::ComparisonOp values of the two "always" spellings (static_assert'ed where the facts are made).
inline constexpr std::uint32_t kAlwaysD3D = 8;
inline constexpr std::uint32_t kAlwaysGL = 0x207;
inline constexpr std::size_t kTargets = 8;

/// The draw's registers the cut reads (E's engine at the draw; R plays the same view).
struct RegsFacts {
    bool counting{};           ///< zpass_pixel_count_enable
    bool alpha_to_coverage{};  ///< anti_alias_alpha_control.alpha_to_coverage
    bool alpha_to_one{};       ///< anti_alias_alpha_control.alpha_to_one
    bool alpha_test_enabled{}; ///< alpha_test_enabled
    std::uint32_t alpha_test_func{kAlwaysGL};
    bool color_mask_common{};
    std::uint32_t rt_count{};                      ///< rt_control.count
    std::array<std::uint8_t, kTargets> rt_map{};   ///< rt_control.Map(slot)
    std::array<bool, kTargets> rt_has_format{};    ///< rt[i].format != NONE
    std::array<std::uint8_t, kTargets> color_masks{}; ///< color_mask[i]: R, G, B, A in bits 0..3
};

struct RegsVerdict {
    bool counting{};
    bool colour_off{};
    bool refused{}; ///< colour off, but alpha to coverage, alpha to one or a live alpha test
};

/// Colour off when no target with a format takes a write, read both ways the code maps slots: the target i with the mask
/// of slot i (direct), and the target rt_control.Map(slot) of each slot below the count with the slot's mask (mapped). A
/// superset of both readings: the draw passes only when neither can write.
[[nodiscard]] constexpr RegsVerdict ClassifyRegs(const RegsFacts& regs) noexcept {
    const auto mask_of = [&regs](std::size_t slot) {
        return regs.color_masks[regs.color_mask_common ? 0 : slot] & 0xFU;
    };
    bool writes = false;
    for (std::size_t index = 0; index < kTargets && !writes; ++index) {
        writes = regs.rt_has_format[index] && mask_of(index) != 0;
    }
    const std::size_t count = regs.rt_count < kTargets ? regs.rt_count : kTargets;
    for (std::size_t slot = 0; slot < count && !writes; ++slot) {
        const std::size_t target = regs.rt_map[slot];
        writes = target < kTargets && regs.rt_has_format[target] && mask_of(slot) != 0;
    }
    const bool alpha_test =
        regs.alpha_test_enabled && regs.alpha_test_func != kAlwaysGL && regs.alpha_test_func != kAlwaysD3D;
    return RegsVerdict{
        .counting = regs.counting,
        .colour_off = !writes,
        .refused = regs.alpha_to_coverage || regs.alpha_to_one || alpha_test,
    };
}

/// What the full pipeline's key says (the pixel program's own facts come from its Shader::Info).
struct PipelineFacts {
    bool has_pixel{};             ///< unique_hashes[5] != 0
    bool mesh{};                  ///< IsMeshPipeline
    bool key_alpha_test_always{}; ///< key.state.alpha_test_func is the packed Always_GL
    bool dual_source_blend{};     ///< key.state.attachment0_dual_source_blend
};

/// Whether the pixel program writes memory: a written storage buffer, image or image buffer, a global store or write, an
/// atomic. A read-only storage buffer or image is not a write (the deliberate difference from the statistics-only
/// IsFragmentOcclLeanEligible, which refuses any).
[[nodiscard]] inline bool PixelStores(const Shader::Info& pixel) noexcept {
    for (const auto& desc : pixel.storage_buffers_descriptors) {
        if (desc.is_written) {
            return true;
        }
    }
    for (const auto& desc : pixel.image_descriptors) {
        if (desc.is_written) {
            return true;
        }
    }
    for (const auto& desc : pixel.image_buffer_descriptors) {
        if (desc.is_written) {
            return true;
        }
    }
    return pixel.stores_global_memory || pixel.uses_global_subword_write || pixel.uses_typeless_image_writes ||
           pixel.uses_global_atomics || pixel.uses_atomic_image_u32 || pixel.uses_int64_bit_atomics ||
           pixel.uses_global_increment || pixel.uses_global_decrement || pixel.uses_shared_increment ||
           pixel.uses_shared_decrement || pixel.uses_atomic_f32_add || pixel.uses_atomic_f16x2_add ||
           pixel.uses_atomic_f16x2_min || pixel.uses_atomic_f16x2_max || pixel.uses_atomic_f32x2_add ||
           pixel.uses_atomic_f32x2_min || pixel.uses_atomic_f32x2_max || pixel.uses_atomic_s32_min ||
           pixel.uses_atomic_s32_max;
}

/// The pipeline's class, in the order the checks run (the first that holds names it).
[[nodiscard]] inline PipelineClass ClassifyPipeline(const PipelineFacts& facts, const Shader::Info& pixel) noexcept {
    if (!facts.has_pixel) {
        return PipelineClass::NoPixel;
    }
    if (facts.mesh) {
        return PipelineClass::Mesh;
    }
    if (!facts.key_alpha_test_always || facts.dual_source_blend) {
        return PipelineClass::KeyState;
    }
    if (pixel.uses_demote_to_helper_invocation) {
        return PipelineClass::Discards;
    }
    if (pixel.stores_frag_depth || pixel.stores_sample_mask) {
        return PipelineClass::DepthOrMask;
    }
    if (PixelStores(pixel)) {
        return PipelineClass::Stores;
    }
    return PipelineClass::Lean;
}

/// Stages 0 (vertex) to 3 (geometry): what E's fill, CaptureHandles and R's configure take from the vertex side.
inline constexpr std::size_t kVertexStages = 4;

/// One pipeline's vertex side, as GraphicsPipeline exposes it (spans over its own arrays, at least kVertexStages long).
template <class SizesRow>
struct VertexSide {
    bool dynamic_vertex_input{};
    bool texel_buffers{};
    bool split_body{};
    bool descriptor_buffer{};
    bool mesh{};
    std::span<const Shader::Info> infos;
    std::span<const std::uint32_t> uniform_masks;
    std::span<const SizesRow> uniform_sizes;
};

/// Whether the sibling's vertex side is the full pipeline's: only a pixel-less copy of the same vertex side is the cut.
template <class SizesRow>
[[nodiscard]] bool VertexSideSame(const VertexSide<SizesRow>& full, const VertexSide<SizesRow>& sibling) noexcept {
    if (full.dynamic_vertex_input != sibling.dynamic_vertex_input || full.texel_buffers != sibling.texel_buffers ||
        full.split_body != sibling.split_body || full.descriptor_buffer != sibling.descriptor_buffer ||
        full.mesh != sibling.mesh) {
        return false;
    }
    if (full.infos.size() < kVertexStages || sibling.infos.size() < kVertexStages ||
        full.uniform_masks.size() < kVertexStages || sibling.uniform_masks.size() < kVertexStages ||
        full.uniform_sizes.size() < kVertexStages || sibling.uniform_sizes.size() < kVertexStages) {
        return false; // not a graphics pipeline's arrays: never the same
    }
    for (std::size_t stage = 0; stage < kVertexStages; ++stage) {
        if (full.uniform_masks[stage] != sibling.uniform_masks[stage] ||
            full.uniform_sizes[stage] != sibling.uniform_sizes[stage]) {
            return false;
        }
        const Shader::Info& x = full.infos[stage];
        const Shader::Info& y = sibling.infos[stage];
        if (x.constant_buffer_mask != y.constant_buffer_mask ||
            x.storage_buffers_descriptors.size() != y.storage_buffers_descriptors.size() ||
            x.texture_descriptors.size() != y.texture_descriptors.size() ||
            Shader::NumDescriptors(x.image_descriptors) != Shader::NumDescriptors(y.image_descriptors) ||
            Shader::NumDescriptors(x.texture_buffer_descriptors) !=
                Shader::NumDescriptors(y.texture_buffer_descriptors) ||
            Shader::NumDescriptors(x.image_buffer_descriptors) != Shader::NumDescriptors(y.image_buffer_descriptors) ||
            x.index_programs != y.index_programs) {
            return false;
        }
        for (std::size_t i = 0; i < x.storage_buffers_descriptors.size(); ++i) {
            const auto& p = x.storage_buffers_descriptors[i];
            const auto& q = y.storage_buffers_descriptors[i];
            if (p.cbuf_index != q.cbuf_index || p.cbuf_offset != q.cbuf_offset || p.is_written != q.is_written ||
                p.indirect_offset != q.indirect_offset) {
                return false;
            }
        }
        for (std::size_t i = 0; i < x.texture_descriptors.size(); ++i) {
            const auto& p = x.texture_descriptors[i];
            const auto& q = y.texture_descriptors[i];
            if (p.cbuf_index != q.cbuf_index || p.cbuf_offset != q.cbuf_offset || p.count != q.count ||
                p.index_program != q.index_program || p.type != q.type) {
                return false;
            }
        }
    }
    return true;
}

/// What a Lean draw's sibling leaves out of the pixel stage (the full pipeline's own resources).
[[nodiscard]] inline std::array<std::uint64_t, 4> PixelResources(std::uint32_t pixel_uniform_mask,
                                                                 const Shader::Info& pixel) noexcept {
    std::uint64_t uniforms = 0;
    for (std::uint32_t mask = pixel_uniform_mask; mask != 0; mask &= mask - 1) {
        ++uniforms;
    }
    return {uniforms,
            static_cast<std::uint64_t>(Shader::NumDescriptors(pixel.texture_descriptors)) +
                Shader::NumDescriptors(pixel.image_descriptors),
            pixel.storage_buffers_descriptors.size(), pixel.index_programs.size()};
}

/// The window counts of the policy's line.
struct Snapshot {
    std::uint64_t draws{};        ///< E's posted lookups seen with the policy on (a built full pipeline)
    std::uint64_t counting{};     ///< ... with sample counting on
    std::uint64_t colour_off{};   ///< ... with no colour write
    std::uint64_t regs_refused{}; ///< colour off, but alpha to coverage, alpha to one or a live alpha test
    std::array<std::uint64_t, kClasses> by_class{}; ///< colour-off draws not refused, by their pipeline's class
    std::uint64_t pixel_uniforms{}; ///< of the Lean draws: the pixel stage's enabled uniform buffers
    std::uint64_t pixel_textures{}; ///< ... texture and image descriptors (elements)
    std::uint64_t pixel_storage{};  ///< ... storage buffers
    std::uint64_t pixel_programs{}; ///< ... index programs
    std::uint64_t drawn_lean{};     ///< on: the sibling was returned
    std::uint64_t not_ready{};      ///< verify, on: no sibling yet (budget, translating) or not built
    std::uint64_t ready_unused{};   ///< verify: the sibling was ready, the full pipeline drew
    std::uint64_t made{};           ///< siblings translated
    std::uint64_t found{};          ///< siblings found in the cache
    std::uint64_t failed{};         ///< siblings that did not translate or build
    std::uint64_t compared{};       ///< siblings whose vertex side was compared
    std::uint64_t differ{};         ///< ... and differed (refused)
};

/// E is the one writer (load and store, no read-modify-write on the draw path); the counters only grow, and the report
/// (one reader) takes the difference from its last read, so an increment is never lost to a reset.
struct Counters {
    struct Cells {
        std::atomic<std::uint64_t> draws{}, counting{}, colour_off{}, regs_refused{};
        std::array<std::atomic<std::uint64_t>, kClasses> by_class{};
        std::atomic<std::uint64_t> pixel_uniforms{}, pixel_textures{}, pixel_storage{}, pixel_programs{}, drawn_lean{},
            not_ready{}, ready_unused{}, made{}, found{}, failed{}, compared{}, differ{};
    } cells;
    Snapshot last; ///< the reader's: the totals at its last Take

    static void Add(std::atomic<std::uint64_t>& cell, std::uint64_t value = 1) noexcept {
        cell.store(cell.load(std::memory_order_relaxed) + value, std::memory_order_relaxed);
    }
    void NoteClass(PipelineClass pipeline_class) noexcept {
        Add(cells.by_class[static_cast<std::size_t>(pipeline_class)]);
    }
    void NoteLean(const std::array<std::uint64_t, 4>& resources) noexcept {
        NoteClass(PipelineClass::Lean);
        Add(cells.pixel_uniforms, resources[0]);
        Add(cells.pixel_textures, resources[1]);
        Add(cells.pixel_storage, resources[2]);
        Add(cells.pixel_programs, resources[3]);
    }
    /// The counts since the last Take (the reader's thread only).
    [[nodiscard]] Snapshot Take() noexcept {
        const auto take = [](const std::atomic<std::uint64_t>& cell, std::uint64_t& seen) {
            const std::uint64_t now = cell.load(std::memory_order_relaxed);
            const std::uint64_t delta = now - seen;
            seen = now;
            return delta;
        };
        Snapshot s;
        s.draws = take(cells.draws, last.draws);
        s.counting = take(cells.counting, last.counting);
        s.colour_off = take(cells.colour_off, last.colour_off);
        s.regs_refused = take(cells.regs_refused, last.regs_refused);
        for (std::size_t i = 0; i < kClasses; ++i) {
            s.by_class[i] = take(cells.by_class[i], last.by_class[i]);
        }
        s.pixel_uniforms = take(cells.pixel_uniforms, last.pixel_uniforms);
        s.pixel_textures = take(cells.pixel_textures, last.pixel_textures);
        s.pixel_storage = take(cells.pixel_storage, last.pixel_storage);
        s.pixel_programs = take(cells.pixel_programs, last.pixel_programs);
        s.drawn_lean = take(cells.drawn_lean, last.drawn_lean);
        s.not_ready = take(cells.not_ready, last.not_ready);
        s.ready_unused = take(cells.ready_unused, last.ready_unused);
        s.made = take(cells.made, last.made);
        s.found = take(cells.found, last.found);
        s.failed = take(cells.failed, last.failed);
        s.compared = take(cells.compared, last.compared);
        s.differ = take(cells.differ, last.differ);
        return s;
    }
};
/// The emulator's (one rasterizer).
inline Counters counters;

/// The policy's line: said with the policy not off only (zeros included); rates per second of the window, the pixel
/// stage's resources as an average per Lean draw.
[[nodiscard]] inline std::string FormatLine(const Snapshot& c, double seconds, Mode mode) {
    using ShaderBuildStats::Fixed;
    const auto per_second = [&](std::uint64_t value) {
        return Fixed(seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0, 0) + "/s";
    };
    const std::uint64_t lean = c.by_class[static_cast<std::size_t>(PipelineClass::Lean)];
    const auto each = [lean](std::uint64_t sum) {
        return Fixed(lean != 0 ? static_cast<double>(sum) / static_cast<double>(lean) : 0.0, 2);
    };
    std::string refused;
    for (std::size_t i = 1; i < kClasses; ++i) {
        refused += (i == 1 ? "" : ", ") + std::string{kClassNames[i]} + " " + per_second(c.by_class[i]);
    }
    return std::string{"Occlusion lean (occl_lean="} + Name(mode) + "; 10.65.2): draws " + per_second(c.draws) +
           ", colour off " + per_second(c.colour_off) + ", counting " + per_second(c.counting) +
           "; colour off but refused by the registers " + per_second(c.regs_refused) + "; lean " + per_second(lean) +
           ", each skips " + each(c.pixel_uniforms) + " pixel UBOs, " + each(c.pixel_textures) + " textures, " +
           each(c.pixel_storage) + " storage, " + each(c.pixel_programs) + " index programs; kept full: " + refused +
           "; drawn lean " + per_second(c.drawn_lean) + ", not ready " + per_second(c.not_ready) +
           ", verify ready but full drew " + per_second(c.ready_unused) + "; siblings made " + std::to_string(c.made) +
           ", found " + std::to_string(c.found) + ", failed " + std::to_string(c.failed) + "; vertex side compared " +
           std::to_string(c.compared) + ", differ " + std::to_string(c.differ);
}

} // namespace VideoCommon::OcclLean

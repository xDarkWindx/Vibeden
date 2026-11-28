// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.65.2 (occl_lean): the pure parts of video_core/occl_lean.h, the registers' verdict, the
// pipeline's class, the vertex side's comparison, the counters and the line. Does not cover the wiring in
// PipelineCache::OcclLeanPipeline nor RasterizerVulkan::TryPostDraw (Vulkan).

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/policy_registry.h"
#include "video_core/occl_lean.h"

namespace {
namespace OL = VideoCommon::OcclLean;
using OL::PipelineClass;

/// Every target bound with a format, the identity map, every mask off: a colour-off draw.
OL::RegsFacts ColourOff() {
    OL::RegsFacts regs;
    regs.rt_count = 8;
    for (std::uint8_t i = 0; i < 8; ++i) {
        regs.rt_map[i] = i;
        regs.rt_has_format[i] = true;
    }
    return regs;
}

Shader::StorageBufferDescriptor Storage(std::uint32_t index, std::uint32_t offset, bool written) {
    Shader::StorageBufferDescriptor desc{};
    desc.cbuf_index = index;
    desc.cbuf_offset = offset;
    desc.count = 1;
    desc.is_written = written;
    return desc;
}

OL::PipelineFacts Facts() {
    return OL::PipelineFacts{.has_pixel = true, .mesh = false, .key_alpha_test_always = true, .dual_source_blend = false};
}

using Row = std::array<std::uint32_t, 4>;
struct Side {
    std::array<Shader::Info, 5> infos{};
    std::array<std::uint32_t, 5> masks{};
    std::array<Row, 5> sizes{};
    bool dynamic_vertex_input{}, texel_buffers{}, split_body{true}, descriptor_buffer{}, mesh{};
    OL::VertexSide<Row> View() const {
        return OL::VertexSide<Row>{.dynamic_vertex_input = dynamic_vertex_input,
                                   .texel_buffers = texel_buffers,
                                   .split_body = split_body,
                                   .descriptor_buffer = descriptor_buffer,
                                   .mesh = mesh,
                                   .infos = infos,
                                   .uniform_masks = masks,
                                   .uniform_sizes = sizes};
    }
};

/// A vertex side with something in every compared field of every vertex stage.
Side Filled() {
    Side side;
    for (std::size_t stage = 0; stage < 5; ++stage) {
        Shader::Info& info = side.infos[stage];
        side.masks[stage] = 0x5U;
        side.sizes[stage] = Row{16, 0, 64, 0};
        info.constant_buffer_mask = 0x5U;
        info.storage_buffers_descriptors.push_back(Storage(1, 0x10, false));
        info.texture_descriptors.push_back({});
        info.texture_descriptors.back().type = Shader::TextureType::Color2D;
        info.texture_descriptors.back().cbuf_index = 2;
        info.texture_descriptors.back().cbuf_offset = 0x20;
        info.texture_descriptors.back().count = 1;
        info.image_descriptors.push_back({});
        info.image_descriptors.back().count = 1;
        info.texture_buffer_descriptors.push_back({});
        info.texture_buffer_descriptors.back().count = 1;
        info.image_buffer_descriptors.push_back({});
        info.image_buffer_descriptors.back().count = 1;
        info.index_programs.push_back({1, 2});
    }
    return side;
}
} // Anonymous namespace

TEST_CASE("policy occl_lean: the pure mode follows the policy's projection and names", "[policy-pure]") {
    static_assert(static_cast<int>(OL::Mode::Off) == static_cast<int>(Core::Policy::OcclLean::Off));
    static_assert(static_cast<int>(OL::Mode::Dry) == static_cast<int>(Core::Policy::OcclLean::Dry));
    static_assert(static_cast<int>(OL::Mode::Verify) == static_cast<int>(Core::Policy::OcclLean::Verify));
    static_assert(static_cast<int>(OL::Mode::On) == static_cast<int>(Core::Policy::OcclLean::On));
    const auto& modes = Core::Policy::kEntries[Core::Policy::IndexOf("occl_lean")].modes;
    for (const OL::Mode mode : {OL::Mode::Off, OL::Mode::Dry, OL::Mode::Verify, OL::Mode::On}) {
        CHECK(modes[static_cast<std::size_t>(mode)].name == OL::Name(mode));
    }
    CHECK(OL::kClassNames.size() == OL::kClasses);
}

TEST_CASE("policy occl_lean: ClassifyRegs reads colour writes by the target index and by the mapped slot", "[policy-pure]") {
    {
        const auto verdict = OL::ClassifyRegs(ColourOff());
        CHECK(verdict.colour_off);
        CHECK_FALSE(verdict.refused);
        CHECK_FALSE(verdict.counting);
    }
    {
        // Counting is said, never required.
        auto regs = ColourOff();
        regs.counting = true;
        const auto verdict = OL::ClassifyRegs(regs);
        CHECK(verdict.counting);
        CHECK(verdict.colour_off);
    }
    {
        // No target with a format: any mask writes nothing (a depth-only pass).
        auto regs = ColourOff();
        regs.rt_has_format.fill(false);
        regs.color_masks.fill(0xF);
        CHECK(OL::ClassifyRegs(regs).colour_off);
    }
    for (std::uint8_t bit = 0; bit < 4; ++bit) {
        // Each component bit is a write.
        INFO(static_cast<int>(bit));
        auto regs = ColourOff();
        regs.color_masks[3] = static_cast<std::uint8_t>(1U << bit);
        CHECK_FALSE(OL::ClassifyRegs(regs).colour_off);
    }
    {
        // Bits above the four components are not a write.
        auto regs = ColourOff();
        regs.color_masks.fill(0xF0);
        CHECK(OL::ClassifyRegs(regs).colour_off);
    }
    {
        // Direct reading: target 5 has a format and mask 5 writes; past the count, so only the index reading sees it.
        auto regs = ColourOff();
        regs.rt_count = 2;
        regs.rt_has_format.fill(false);
        regs.rt_has_format[5] = true;
        regs.color_masks[5] = 0x1;
        CHECK_FALSE(OL::ClassifyRegs(regs).colour_off);
    }
    {
        // Mapped reading: slot 1 maps to target 6, which has a format; mask 1 writes, mask 6 does not, and target 1 has
        // no format: only the mapped reading sees it.
        auto regs = ColourOff();
        regs.rt_count = 2;
        regs.rt_has_format.fill(false);
        regs.rt_has_format[6] = true;
        regs.rt_map[1] = 6;
        regs.color_masks[1] = 0x8;
        CHECK_FALSE(OL::ClassifyRegs(regs).colour_off);
        // The same slot past the count: not bound, nothing written.
        regs.rt_count = 1;
        CHECK(OL::ClassifyRegs(regs).colour_off);
        // A count above 8 is clamped (the slots read stay 0..7).
        regs.rt_count = 15;
        CHECK_FALSE(OL::ClassifyRegs(regs).colour_off);
    }
    {
        // The common mask: mask 0 applies to every target, whatever the others say.
        auto regs = ColourOff();
        regs.color_mask_common = true;
        regs.color_masks[0] = 0;
        regs.color_masks[4] = 0xF;
        CHECK(OL::ClassifyRegs(regs).colour_off);
        regs.color_masks[0] = 0x2;
        regs.color_masks[4] = 0;
        regs.rt_has_format.fill(false);
        regs.rt_has_format[4] = true;
        CHECK_FALSE(OL::ClassifyRegs(regs).colour_off);
    }
}

TEST_CASE("policy occl_lean: ClassifyRegs refuses alpha to coverage, alpha to one and a live alpha test", "[policy-pure]") {
    {
        auto regs = ColourOff();
        regs.alpha_to_coverage = true;
        const auto verdict = OL::ClassifyRegs(regs);
        CHECK(verdict.refused);
        CHECK(verdict.colour_off); // refused is said apart from colour off
    }
    {
        auto regs = ColourOff();
        regs.alpha_to_one = true;
        CHECK(OL::ClassifyRegs(regs).refused);
    }
    {
        auto regs = ColourOff();
        regs.alpha_test_enabled = true;
        regs.alpha_test_func = 0x201; // Less_GL
        CHECK(OL::ClassifyRegs(regs).refused);
        regs.alpha_test_func = 2; // Less_D3D
        CHECK(OL::ClassifyRegs(regs).refused);
        // Always, in either spelling, tests nothing.
        regs.alpha_test_func = OL::kAlwaysGL;
        CHECK_FALSE(OL::ClassifyRegs(regs).refused);
        regs.alpha_test_func = OL::kAlwaysD3D;
        CHECK_FALSE(OL::ClassifyRegs(regs).refused);
        // A function with the test off tests nothing.
        regs.alpha_test_enabled = false;
        regs.alpha_test_func = 0x201;
        CHECK_FALSE(OL::ClassifyRegs(regs).refused);
    }
}

TEST_CASE("policy occl_lean: ClassifyPipeline names each class in its order", "[policy-pure]") {
    Shader::Info pixel;
    CHECK(OL::ClassifyPipeline(Facts(), pixel) == PipelineClass::Lean);
    {
        auto facts = Facts();
        facts.has_pixel = false;
        facts.mesh = true; // the first check that holds names the class
        CHECK(OL::ClassifyPipeline(facts, pixel) == PipelineClass::NoPixel);
    }
    {
        auto facts = Facts();
        facts.mesh = true;
        facts.key_alpha_test_always = false;
        CHECK(OL::ClassifyPipeline(facts, pixel) == PipelineClass::Mesh);
    }
    {
        auto facts = Facts();
        facts.key_alpha_test_always = false;
        CHECK(OL::ClassifyPipeline(facts, pixel) == PipelineClass::KeyState);
        facts.key_alpha_test_always = true;
        facts.dual_source_blend = true;
        CHECK(OL::ClassifyPipeline(facts, pixel) == PipelineClass::KeyState);
    }
    {
        Shader::Info discards;
        discards.uses_demote_to_helper_invocation = true;
        discards.stores_frag_depth = true;
        CHECK(OL::ClassifyPipeline(Facts(), discards) == PipelineClass::Discards);
    }
    {
        Shader::Info depth;
        depth.stores_frag_depth = true;
        depth.stores_global_memory = true;
        CHECK(OL::ClassifyPipeline(Facts(), depth) == PipelineClass::DepthOrMask);
        Shader::Info mask;
        mask.stores_sample_mask = true;
        CHECK(OL::ClassifyPipeline(Facts(), mask) == PipelineClass::DepthOrMask);
    }
    // Every write or atomic flag alone makes it Stores.
    using Flag = bool Shader::Info::*;
    for (const Flag flag : std::array<Flag, 19>{
             &Shader::Info::stores_global_memory, &Shader::Info::uses_global_subword_write,
             &Shader::Info::uses_typeless_image_writes, &Shader::Info::uses_global_atomics,
             &Shader::Info::uses_atomic_image_u32, &Shader::Info::uses_int64_bit_atomics,
             &Shader::Info::uses_global_increment, &Shader::Info::uses_global_decrement,
             &Shader::Info::uses_shared_increment, &Shader::Info::uses_shared_decrement,
             &Shader::Info::uses_atomic_f32_add, &Shader::Info::uses_atomic_f16x2_add,
             &Shader::Info::uses_atomic_f16x2_min, &Shader::Info::uses_atomic_f16x2_max,
             &Shader::Info::uses_atomic_f32x2_add, &Shader::Info::uses_atomic_f32x2_min,
             &Shader::Info::uses_atomic_f32x2_max, &Shader::Info::uses_atomic_s32_min,
             &Shader::Info::uses_atomic_s32_max}) {
        Shader::Info info;
        info.*flag = true;
        CHECK(OL::ClassifyPipeline(Facts(), info) == PipelineClass::Stores);
    }
    {
        // A read-only storage buffer is Lean (the gain is there); written, it is Stores.
        Shader::Info info;
        info.storage_buffers_descriptors.push_back(Storage(0, 0, false));
        CHECK(OL::ClassifyPipeline(Facts(), info) == PipelineClass::Lean);
        info.storage_buffers_descriptors.push_back(Storage(0, 8, true));
        CHECK(OL::ClassifyPipeline(Facts(), info) == PipelineClass::Stores);
    }
    {
        Shader::Info info;
        info.image_descriptors.push_back({});
        info.image_descriptors.back().is_written = false;
        CHECK(OL::ClassifyPipeline(Facts(), info) == PipelineClass::Lean);
        info.image_descriptors.back().is_written = true;
        CHECK(OL::ClassifyPipeline(Facts(), info) == PipelineClass::Stores);
    }
    {
        Shader::Info info;
        info.image_buffer_descriptors.push_back({});
        info.image_buffer_descriptors.back().is_written = false;
        CHECK(OL::ClassifyPipeline(Facts(), info) == PipelineClass::Lean);
        info.image_buffer_descriptors.back().is_written = true;
        CHECK(OL::ClassifyPipeline(Facts(), info) == PipelineClass::Stores);
    }
    {
        // Textures, uniform buffers and colour outputs change nothing the sibling misses.
        Shader::Info info;
        info.texture_descriptors.push_back({});
        info.constant_buffer_mask = 0xFF;
        info.stores_frag_color.fill(true);
        CHECK(OL::ClassifyPipeline(Facts(), info) == PipelineClass::Lean);
    }
}

TEST_CASE("policy occl_lean: VertexSideSame refuses each difference of stages 0 to 3 and ignores the pixel stage", "[policy-pure]") {
    const Side full = Filled();
    CHECK(OL::VertexSideSame(full.View(), full.View()));
    {
        // The pixel stage is what the sibling leaves out: it may differ in everything.
        Side sibling = full;
        sibling.infos[4] = Shader::Info{};
        sibling.masks[4] = 0;
        sibling.sizes[4] = Row{};
        CHECK(OL::VertexSideSame(full.View(), sibling.View()));
    }
    using Edit = void (*)(Side&);
    const auto refuse = [&full](const char* what, Edit edit) {
        INFO(what);
        Side sibling = full;
        edit(sibling);
        CHECK_FALSE(OL::VertexSideSame(full.View(), sibling.View()));
    };
    refuse("dynamic vertex input", [](Side& s) { s.dynamic_vertex_input = true; });
    refuse("texel buffers", [](Side& s) { s.texel_buffers = true; });
    refuse("split body", [](Side& s) { s.split_body = false; });
    refuse("descriptor buffer", [](Side& s) { s.descriptor_buffer = true; });
    refuse("mesh", [](Side& s) { s.mesh = true; });
    for (std::size_t stage = 0; stage < 4; ++stage) {
        INFO(stage);
        static std::size_t at;
        at = stage;
        refuse("uniform mask", [](Side& s) { s.masks[at] = 0x7U; });
        refuse("uniform size", [](Side& s) { s.sizes[at][2] = 32; });
        refuse("constant buffer mask", [](Side& s) { s.infos[at].constant_buffer_mask = 0x1U; });
        refuse("storage count", [](Side& s) { s.infos[at].storage_buffers_descriptors.push_back({}); });
        refuse("storage cbuf index", [](Side& s) { s.infos[at].storage_buffers_descriptors[0].cbuf_index = 3; });
        refuse("storage cbuf offset", [](Side& s) { s.infos[at].storage_buffers_descriptors[0].cbuf_offset = 0x18; });
        refuse("storage written", [](Side& s) { s.infos[at].storage_buffers_descriptors[0].is_written = true; });
        refuse("storage indirect", [](Side& s) { s.infos[at].storage_buffers_descriptors[0].indirect_offset = 8; });
        refuse("texture count", [](Side& s) { s.infos[at].texture_descriptors.push_back({}); });
        refuse("texture cbuf index", [](Side& s) { s.infos[at].texture_descriptors[0].cbuf_index = 4; });
        refuse("texture cbuf offset", [](Side& s) { s.infos[at].texture_descriptors[0].cbuf_offset = 0x28; });
        refuse("texture array count", [](Side& s) { s.infos[at].texture_descriptors[0].count = 2; });
        refuse("texture index program", [](Side& s) { s.infos[at].texture_descriptors[0].index_program = 0; });
        refuse("texture type", [](Side& s) { s.infos[at].texture_descriptors[0].type = Shader::TextureType::Color3D; });
        refuse("image elements", [](Side& s) { s.infos[at].image_descriptors[0].count = 2; });
        refuse("texture buffer elements", [](Side& s) { s.infos[at].texture_buffer_descriptors[0].count = 2; });
        refuse("image buffer elements", [](Side& s) { s.infos[at].image_buffer_descriptors[0].count = 2; });
        refuse("index programs", [](Side& s) { s.infos[at].index_programs[0].push_back(3); });
    }
    {
        // Arrays shorter than the vertex stages are never the same.
        Side sibling = full;
        auto view = sibling.View();
        view.infos = view.infos.first(3);
        CHECK_FALSE(OL::VertexSideSame(full.View(), view));
        CHECK_FALSE(OL::VertexSideSame(view, full.View()));
    }
}

TEST_CASE("policy occl_lean: PixelResources counts what the sibling leaves out of the pixel stage", "[policy-pure]") {
    Shader::Info pixel;
    pixel.texture_descriptors.push_back({});
    pixel.texture_descriptors.back().count = 3;
    pixel.image_descriptors.push_back({});
    pixel.image_descriptors.back().count = 2;
    pixel.storage_buffers_descriptors.push_back({});
    pixel.index_programs.push_back({1});
    pixel.index_programs.push_back({2});
    const auto resources = OL::PixelResources(0b1011U, pixel);
    CHECK(resources[0] == 3);
    CHECK(resources[1] == 5);
    CHECK(resources[2] == 1);
    CHECK(resources[3] == 2);
    CHECK(OL::PixelResources(0, Shader::Info{}) == std::array<std::uint64_t, 4>{});
}

TEST_CASE("policy occl_lean: the counters give the window's difference and the line says each one", "[policy-pure]") {
    OL::Counters c;
    using Cells = OL::Counters;
    Cells::Add(c.cells.draws, 1000);
    Cells::Add(c.cells.counting, 400);
    Cells::Add(c.cells.colour_off, 500);
    Cells::Add(c.cells.regs_refused, 20);
    c.NoteLean({2, 6, 1, 3});
    c.NoteLean({0, 2, 1, 1});
    c.NoteClass(PipelineClass::Stores);
    c.NoteClass(PipelineClass::Discards);
    c.NoteClass(PipelineClass::Discards);
    Cells::Add(c.cells.drawn_lean, 30);
    Cells::Add(c.cells.not_ready, 40);
    Cells::Add(c.cells.ready_unused, 50);
    Cells::Add(c.cells.made, 3);
    Cells::Add(c.cells.found, 4);
    Cells::Add(c.cells.failed, 1);
    Cells::Add(c.cells.compared, 6);
    Cells::Add(c.cells.differ, 2);
    const OL::Snapshot first = c.Take();
    CHECK(first.draws == 1000);
    CHECK(first.counting == 400);
    CHECK(first.colour_off == 500);
    CHECK(first.regs_refused == 20);
    CHECK(first.by_class[static_cast<std::size_t>(PipelineClass::Lean)] == 2);
    CHECK(first.by_class[static_cast<std::size_t>(PipelineClass::Stores)] == 1);
    CHECK(first.by_class[static_cast<std::size_t>(PipelineClass::Discards)] == 2);
    CHECK(first.pixel_uniforms == 2);
    CHECK(first.pixel_textures == 8);
    CHECK(first.pixel_storage == 2);
    CHECK(first.pixel_programs == 4);
    CHECK(first.drawn_lean == 30);
    CHECK(first.not_ready == 40);
    CHECK(first.ready_unused == 50);
    CHECK(first.made == 3);
    CHECK(first.found == 4);
    CHECK(first.failed == 1);
    CHECK(first.compared == 6);
    CHECK(first.differ == 2);
    // The next window starts from the totals: only what was added since.
    Cells::Add(c.cells.draws, 7);
    c.NoteClass(PipelineClass::Discards);
    Cells::Add(c.cells.differ, 1);
    const OL::Snapshot second = c.Take();
    CHECK(second.draws == 7);
    CHECK(second.counting == 0);
    CHECK(second.by_class[static_cast<std::size_t>(PipelineClass::Discards)] == 1);
    CHECK(second.by_class[static_cast<std::size_t>(PipelineClass::Lean)] == 0);
    CHECK(second.pixel_textures == 0);
    CHECK(second.differ == 1);
    CHECK(second.failed == 0);

    // The line over 2 s: rates halved, the pixel stage's resources averaged over the Lean draws (2).
    const std::string line = OL::FormatLine(first, 2.0, OL::Mode::Verify);
    CHECK(line ==
          "Occlusion lean (occl_lean=verify; 10.65.2): draws 500/s, colour off 250/s, counting 200/s; colour off but "
          "refused by the registers 10/s; lean 1/s, each skips 1.00 pixel UBOs, 4.00 textures, 1.00 storage, 2.00 index "
          "programs; kept full: no pixel 0/s, mesh 0/s, key state 0/s, discards 1/s, depth or mask 0/s, stores 0/s, vertex "
          "differs 0/s, failed 0/s; drawn lean 15/s, not ready 20/s, verify ready but full drew 25/s; siblings made 3, "
          "found 4, failed 1; vertex side compared 6, differ 2");
    // No Lean draw: the averages are zero, not a division by zero; a zero window gives zero rates.
    const std::string empty = OL::FormatLine(OL::Snapshot{}, 0.0, OL::Mode::Dry);
    CHECK(empty.starts_with("Occlusion lean (occl_lean=dry; 10.65.2): draws 0/s,"));
    CHECK(empty.find("each skips 0.00 pixel UBOs, 0.00 textures, 0.00 storage, 0.00 index programs") != std::string::npos);
}

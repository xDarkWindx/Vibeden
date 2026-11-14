// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// R4 (docs/architecture-plan.md 12.6): the one list of what the shader translation gives up
// (shader_recompiler/degradation.h) and, per entry, a minimal program that takes the path, against the real IR passes
// and the real SPIR-V backend: the program's counter says how many times, and a control that does not take it says
// zero. The entries no minimal program reaches are listed in docs/architecture-plan.md 12.6.4. Cloud run, with the
// backend objects of tools/native-mesh-harness/run.sh (NATIVE_MESH_BUILD_ONLY=1):
//   NATIVE_IR_TEST=shader_degradations.cpp NATIVE_IR_BACKEND_OBJ=<mesh out>/obj sh tools/native-shader-harness/ir_suite.sh '[degradations]'

#include <functional>
#include <set>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "shader_recompiler/backend/bindings.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/degradation.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/flow_test.h"
#include "shader_recompiler/frontend/ir/ir_emitter.h"
#include "shader_recompiler/frontend/ir/program.h"
#include "shader_recompiler/frontend/maxwell/control_flow.h"
#include "shader_recompiler/frontend/maxwell/structured_control_flow.h"
#include "shader_recompiler/frontend/maxwell/translate/impl/impl.h"
#include "shader_recompiler/frontend/maxwell/translate_program.h"
#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/ir_opt/passes.h"
#include "shader_recompiler/object_pool.h"
#include "shader_recompiler/profile.h"
#include "shader_recompiler/runtime_info.h"
#include "shader_recompiler/shader_info.h"
#include "native_shader_environment.h"

namespace {
namespace IR = Shader::IR;
using Shader::Degradation;
using Shader::Stage;
using NativeShaderTests::EmptyEnvironment;

/// A host that has every feature the backend checks before it degrades: the controls of the tests below.
Shader::Profile FullProfile() {
    Shader::Profile profile;
    profile.supported_spirv = 0x00010400;
    profile.support_descriptor_aliasing = true;
    profile.support_int8 = true;
    profile.support_int16 = true;
    profile.support_int64 = true;
    profile.support_int64_atomics = true;
    profile.support_float_controls = true;
    profile.support_separate_denorm_behavior = true;
    profile.support_fp32_denorm_flush = true;
    profile.support_fp32_denorm_preserve = true;
    profile.support_fp16_denorm_flush = true;
    profile.support_fp16_denorm_preserve = true;
    profile.support_demote_to_helper_invocation = true;
    profile.support_typeless_image_loads = true;
    profile.support_multi_viewport = true;
    profile.support_viewport_index_layer_non_geometry = true;
    profile.support_viewport_mask = true;
    profile.support_geometry_shader_passthrough = true;
    profile.support_geometry_streams = true;
    profile.support_sampled_image_array_nonuniform_indexing = true;
    profile.max_user_clip_distances = 8;
    return profile;
}

struct Emission {
    Stage stage{Stage::Compute};
    Shader::Profile profile{FullProfile()};
    Shader::RuntimeInfo runtime{};
    std::function<void(IR::IREmitter&, IR::Block&)> build;
    std::function<void(IR::Program&)> prepare{[](IR::Program&) {}};
    bool lower_int64{}; ///< run LowerInt64ToInt32 first, as TranslateProgram does for a host without int64
};

/// The program `build` writes, one block, through CollectShaderInfoPass and the SPIR-V emission: its Info after both.
Shader::Info Emit(const Emission& emission) {
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    emission.build(ir, block);
    IR::Program program;
    program.stage = emission.stage;
    program.workgroup_size = {32, 1, 1};
    program.output_vertices = 1;
    program.invocations = 1;
    program.blocks = {&block};
    program.post_order_blocks = {&block};
    program.syntax_list.push_back({{.block = &block}, IR::AbstractSyntaxNode::Type::Block});
    program.syntax_list.push_back({{}, IR::AbstractSyntaxNode::Type::Return});
    if (emission.lower_int64) {
        Shader::Optimization::LowerInt64ToInt32(program);
    }
    // Registers read before a write become undefined values, as in a translated program (the backend has no GetReg).
    Shader::Optimization::SsaRewritePass(program);
    EmptyEnvironment env;
    Shader::Optimization::CollectShaderInfoPass(env, program);
    emission.prepare(program);
    Shader::Backend::Bindings bindings;
    const auto code = Shader::Backend::SPIRV::EmitSPIRV(emission.profile, emission.runtime, program, bindings);
    REQUIRE(code.size() > 5);
    return program.info;
}

u32 Count(const Shader::Info& info, Degradation id) {
    return Shader::DegradationCount(info, id);
}

/// Every other entry stays zero: a test sees only the path it means.
void RequireOnly(const Shader::Info& info, std::initializer_list<Degradation> expected) {
    for (const auto& entry : Shader::DEGRADATIONS) {
        if (std::find(expected.begin(), expected.end(), entry.id) != expected.end()) {
            continue;
        }
        INFO("unexpected entry " << entry.name);
        REQUIRE(Count(info, entry.id) == 0);
    }
}

IR::Inst* LastInst(IR::Block& block) {
    return &block.Instructions().back();
}

/// A bound sampled texture as the texture pass leaves it: the indexed opcode, the descriptor index in the flags and the
/// handle argument replaced by the array index (empty for one element).
void AddTexture(IR::Program& program, u32 count) {
    program.info.texture_descriptors.push_back(Shader::TextureDescriptor{
        .type = Shader::TextureType::Color2D,
        .is_depth = false,
        .is_multisample = false,
        .is_integer = false,
        .has_secondary = false,
        .cbuf_index = 0,
        .cbuf_offset = 0x100,
        .shift_left = 0,
        .secondary_cbuf_index = 0,
        .secondary_cbuf_offset = 0,
        .secondary_shift_left = 0,
        .count = count,
        .size_shift = 3,
    });
}

IR::Value Coords2D(IR::IREmitter& ir) {
    return ir.CompositeConstruct(ir.Imm32(0.5f), ir.Imm32(0.5f));
}

IR::TextureInstInfo Info2D(bool has_bias = false) {
    IR::TextureInstInfo info{};
    info.type.Assign(Shader::TextureType::Color2D);
    info.has_bias.Assign(has_bias ? 1 : 0);
    return info;
}
} // Anonymous namespace

TEST_CASE("Every degradation has a name of its own, a severity and a description", "[degradations]") {
    std::set<std::string_view> names;
    size_t index{};
    for (const auto& entry : Shader::DEGRADATIONS) {
        INFO("entry " << index << " " << entry.name);
        REQUIRE(static_cast<size_t>(entry.id) == index++);
        REQUIRE(!entry.name.empty());
        REQUIRE(!entry.description.empty());
        REQUIRE(names.insert(entry.name).second);
        REQUIRE(Shader::SeverityName(entry.severity) != "unknown");
        REQUIRE(&Shader::EntryOf(entry.id) == &entry);
    }
    REQUIRE(names.size() == Shader::NUM_DEGRADATIONS);
}

TEST_CASE("Mirrored entries read their Info field and the others the counters", "[degradations]") {
    // The six fields that existed before the list keep their own writers and readers; DegradationCount reads them,
    // and a Record of a mirrored entry would be lost (never done). Every other entry reads its counter.
    for (const auto& entry : Shader::DEGRADATIONS) {
        INFO(entry.name);
        Shader::Info info;
        info.degradations.Record(entry.id, 7);
        REQUIRE(Count(info, entry.id) == (entry.mirrored ? 0U : 7U));
    }
    Shader::Info info;
    info.untracked_global_accesses = 1;
    info.untracked_global_no_low_address = 2;
    info.storage_candidates_dropped = 3;
    info.undeclared_dynamic_pointer_leaves = 4;
    info.undefined_u32_values = 5;
    info.undefined_u1_values = 6;
    REQUIRE(Count(info, Degradation::UntrackedGlobalAccess) == 1);
    REQUIRE(Count(info, Degradation::UntrackedGlobalNoLowAddress) == 2);
    REQUIRE(Count(info, Degradation::StorageCandidateDropped) == 3);
    REQUIRE(Count(info, Degradation::UndeclaredDynamicPointerLeaf) == 4);
    REQUIRE(Count(info, Degradation::UndefinedU32) == 5);
    REQUIRE(Count(info, Degradation::UndefinedU1) == 6);
    size_t mirrored{};
    for (const auto& entry : Shader::DEGRADATIONS) {
        mirrored += entry.mirrored ? 1 : 0;
    }
    REQUIRE(mirrored == 6);
}

TEST_CASE("The line of a program lists its entries and its worst severity, undefined values for native only",
          "[degradations]") {
    Shader::Info info;
    REQUIRE_FALSE(Shader::WorstDegradation(info, true).has_value());
    REQUIRE(Shader::DegradationList(info, true).empty());
    info.undefined_u32_values = 3;
    REQUIRE(Shader::WorstDegradation(info, true) == Shader::DegradationSeverity::Informational);
    REQUIRE_FALSE(Shader::WorstDegradation(info, false).has_value());
    REQUIRE(Shader::DegradationList(info, true) == " undefined_u32=3");
    REQUIRE(Shader::DegradationList(info, false).empty());
    info.degradations.Record(Degradation::Fp32DenormFlushAndPreserve);
    REQUIRE(Shader::WorstDegradation(info, true) == Shader::DegradationSeverity::Precision);
    info.degradations.Record(Degradation::BarrierWithoutDeviceMemory, 2);
    // R5 (docs/architecture-plan.md 12.6.6): the barrier entry is informational, so it alone keeps Precision the worst.
    REQUIRE(Shader::EntryOf(Degradation::BarrierWithoutDeviceMemory).severity ==
            Shader::DegradationSeverity::Informational);
    REQUIRE(Shader::WorstDegradation(info, true) == Shader::DegradationSeverity::Precision);
    info.untracked_global_accesses = 4;
    REQUIRE(Shader::WorstDegradation(info, false) == Shader::DegradationSeverity::Image);
    REQUIRE(Shader::DegradationList(info, true) ==
            " untracked_global_access=4 undefined_u32=3 fp32_denorm_flush_and_preserve=1 barrier_without_device_memory=2");
}

TEST_CASE("The VertexB degradations join the merged program's", "[degradations]") {
    Shader::Degradations a, b;
    a.Record(Degradation::LoopSafetyGuard);
    b.Record(Degradation::LoopSafetyGuard, 2);
    b.Record(Degradation::DemoteAsKill);
    a.Join(b);
    REQUIRE(a.Count(Degradation::LoopSafetyGuard) == 3);
    REQUIRE(a.Count(Degradation::DemoteAsKill) == 1);
}

// ---- Maxwell frontend ----

namespace {
/// One instruction through the Maxwell translator, as Translate runs it: the degradations it recorded.
Shader::Degradations TranslateOne(const std::function<void(Shader::Maxwell::TranslatorVisitor&)>& run,
                                  u32 local_size = 0) {
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    env.local_size = local_size;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    run(visitor);
    return degradations;
}

void RequireOnlyRecorded(const Shader::Degradations& degradations, Degradation expected, u32 count) {
    for (const auto& entry : Shader::DEGRADATIONS) {
        INFO(entry.name);
        REQUIRE(degradations.Count(entry.id) == (entry.id == expected ? count : 0U));
    }
}
} // Anonymous namespace

TEST_CASE("A MOV with a lane mask other than 0xf and 0x1 is counted (M-10)", "[degradations]") {
    // MOV R1, R2 with the mask in bits 39..42 (MOV_reg) or 12..15 (MOV32I).
    for (const u64 mask : {0xfULL, 0x1ULL, 0x3ULL}) {
        const u64 insn{0x5c98000000000001ULL | (u64{2} << 20) | (mask << 39)};
        const auto degradations = TranslateOne([&](auto& v) { v.MOV_reg(insn); });
        INFO("mask " << mask);
        RequireOnlyRecorded(degradations, Degradation::MaskedMoveSkipped, mask == 0x3 ? 1U : 0U);
    }
    const auto immediate = TranslateOne([](auto& v) { v.MOV32I(0x0100000000000001ULL | (u64{0x5} << 12)); });
    RequireOnlyRecorded(immediate, Degradation::MaskedMoveSkipped, 1);
}

TEST_CASE("A VOTE of a vertex, tessellation or geometry program is counted (M-10)", "[degradations]") {
    RequireOnlyRecorded(TranslateOne([](auto& v) { v.VOTE_vtg(0x50e0000000000000ULL); }), Degradation::VoteVtgSkipped, 1);
    // The fragment and compute form translates.
    RequireOnlyRecorded(TranslateOne([](auto& v) { v.VOTE(0x50d8000000000000ULL | 0xffULL); }), Degradation::VoteVtgSkipped,
                        0);
}

TEST_CASE("A local store past the local memory size is counted", "[degradations]") {
    // STL.32 [RZ + offset], R1 with 0x100 bytes of local memory.
    const auto stl = [](u32 offset) {
        return 0xef50000000000001ULL | (u64{0xff} << 8) | (u64{offset} << 20) | (u64{4} << 48);
    };
    RequireOnlyRecorded(TranslateOne([&](auto& v) { v.STL(stl(0x10)); }, 0x100), Degradation::LocalStoreOutOfBoundsDropped,
                        0);
    RequireOnlyRecorded(TranslateOne([&](auto& v) { v.STL(stl(0x100)); }, 0x100),
                        Degradation::LocalStoreOutOfBoundsDropped, 1);
}

TEST_CASE("Special registers read as zero are counted: affinity apart from the unknown ones", "[degradations]") {
    const auto s2r = [](u64 special_register) { return 0xf0c8000000000001ULL | (special_register << 20); };
    RequireOnlyRecorded(TranslateOne([&](auto& v) { v.S2R(s2r(33)); }), Degradation::SpecialRegisterUnknownZero, 0); // TID
    RequireOnlyRecorded(TranslateOne([&](auto& v) { v.S2R(s2r(28)); }), Degradation::SpecialRegisterAffinityZero, 1);
    RequireOnlyRecorded(TranslateOne([&](auto& v) { v.S2R(s2r(84)); }), Degradation::SpecialRegisterUnknownZero, 1);
}

TEST_CASE("FSWZADD with the NDV bit is counted", "[degradations]") {
    for (const u64 ndv : {0ULL, 1ULL}) {
        const u64 insn{0x50f8000000000001ULL | (u64{2} << 8) | (u64{3} << 20) | (ndv << 38)};
        RequireOnlyRecorded(TranslateOne([&](auto& v) { v.FSWZADD(insn); }), Degradation::SwizzledAddNdvIgnored,
                            static_cast<u32>(ndv));
    }
}

TEST_CASE("SAM and RAM, translated to nothing, are counted", "[degradations]") {
    RequireOnlyRecorded(TranslateOne([](auto& v) {
                            v.SAM(0xe370000000000000ULL);
                            v.RAM(0xe380000000000000ULL);
                        }),
                        Degradation::ActiveMaskInstructionSkipped, 2);
}

TEST_CASE("Demotes of a program with more than one return, not combined for a host that needs it, are counted",
          "[degradations]") {
    // Fragment: @P0 KIL; @P1 EXIT; EXIT (two returns), with and without the second return, and with and without the
    // host's need of the demote reorder.
    constexpr u64 Kil = 0xe33000000000000fULL;
    constexpr u64 Exit = 0xe30000000000000fULL;
    for (const bool two_exits : {false, true}) {
        for (const bool reorder : {false, true}) {
            std::vector<u64> code(0x50 / 8);
            std::vector<u64> words{Kil | (u64{0} << 16)};
            if (two_exits) words.push_back(Exit | (u64{1} << 16));
            words.push_back(Exit | (u64{7} << 16));
            for (const u64 word : words) {
                if ((code.size() * 8) % 32 == 0) code.push_back(0);
                code.push_back(word);
            }
            class ExitEnvironment final : public EmptyEnvironment {
            public:
                explicit ExitEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Stage::Fragment; }
                u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
                const std::vector<u64>& code;
            } env{code};
            Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
            Shader::ObjectPool<IR::Inst> inst_pool;
            Shader::ObjectPool<IR::Block> block_pool;
            Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
            Shader::HostTranslateInfo host;
            host.needs_demote_reorder = reorder;
            Shader::Degradations degradations;
            (void)Shader::Maxwell::BuildASL(inst_pool, block_pool, env, cfg, host, degradations);
            INFO("two exits " << two_exits << " reorder " << reorder);
            RequireOnlyRecorded(degradations, Degradation::DemoteCombinationSkipped, two_exits && reorder ? 1U : 0U);
        }
    }
}

TEST_CASE("The FCSM_TR condition code test, read as false, is counted where it is asked for", "[degradations]") {
    constexpr u64 FcsmTr = 28; // IR::FlowTest::FCSM_TR
    static_assert(static_cast<u64>(IR::FlowTest::FCSM_TR) == FcsmTr);
    for (const u64 test : {u64{15} /* T */, FcsmTr}) {
        const u32 expected{test == FcsmTr ? 1U : 0U};
        RequireOnlyRecorded(TranslateOne([&](auto& v) { v.CSET(0x5098000000000001ULL | (test << 8) | (u64{7} << 39)); }),
                            Degradation::FlowTestFcsmTrFalse, expected);
        RequireOnlyRecorded(TranslateOne([&](auto& v) {
                                v.CSETP(0x50a0000000000000ULL | (u64{0} << 3) | (u64{7} << 0) | (test << 8) |
                                        (u64{7} << 39));
                            }),
                            Degradation::FlowTestFcsmTrFalse, expected);
    }
    // A branch condition: BRA.FCSM_TR over one instruction, then EXIT (a compute program through BuildASL).
    constexpr u64 Exit = 0xe30000000000000fULL | (u64{7} << 16);
    for (const u64 test : {u64{15}, FcsmTr}) {
        const u64 bra{0xe240000000000000ULL | test | (u64{7} << 16) | (u64{8} << 20)};
        std::vector<u64> code(0x50 / 8);
        for (const u64 word : {bra, Exit, Exit}) {
            if ((code.size() * 8) % 32 == 0) code.push_back(0);
            code.push_back(word);
        }
        class CodeEnvironment final : public EmptyEnvironment {
        public:
            explicit CodeEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Stage::Compute; }
            u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
            const std::vector<u64>& code;
        } env{code};
        Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
        Shader::ObjectPool<IR::Inst> inst_pool;
        Shader::ObjectPool<IR::Block> block_pool;
        Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
        Shader::HostTranslateInfo host;
        Shader::Degradations degradations;
        (void)Shader::Maxwell::BuildASL(inst_pool, block_pool, env, cfg, host, degradations);
        INFO("branch test " << test);
        REQUIRE(degradations.Count(Degradation::FlowTestFcsmTrFalse) == (test == FcsmTr ? 1U : 0U));
    }
}

TEST_CASE("A frontend degradation reaches the program's Info through TranslateProgram", "[degradations]") {
    // The carrier: TranslateProgram passes program.info.degradations to BuildASL, which passes it to every Translate.
    // A compute program: a MOV with mask 0x3 and the EXIT.
    constexpr u64 MaskedMove = 0x5c98000000000001ULL | (u64{2} << 20) | (u64{0x3} << 39);
    constexpr u64 Exit = 0xe30000000000000fULL | (u64{7} << 16);
    std::vector<u64> code(0x50 / 8);
    for (const u64 word : {MaskedMove, Exit}) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class CodeEnvironment final : public EmptyEnvironment {
    public:
        explicit CodeEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Stage::Compute; }
        bool HasNativeRegisterCopies() const override { return false; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        std::array<u32, 3> WorkgroupSize() const override { return {32, 1, 1}; }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::ObjectPool<IR::Inst> inst_pool;
    Shader::ObjectPool<IR::Block> block_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    Shader::HostTranslateInfo host;
    const IR::Program program{Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, host)};
    REQUIRE(Count(program.info, Degradation::MaskedMoveSkipped) == 1);
}

// ---- IR passes ----

TEST_CASE("A global access found only without the NVN bias is counted", "[degradations]") {
    class SwitchOneEnvironment final : public EmptyEnvironment {
    public:
        bool HasNativeRegisterCopies() const override { return false; }
    };
    for (const u32 offset : {0x110U, 0x800U}) {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        // NVN storage buffers are in bank 0 between 0x100 and 0x700: a pointer at 0x800 is found by the unbiased track.
        const auto address = ir.PackUint2x32(ir.CompositeConstruct(ir.GetCbuf(ir.Imm32(0U), ir.Imm32(offset)),
                                                                   ir.GetCbuf(ir.Imm32(0U), ir.Imm32(offset + 4))));
        (void)ir.LoadGlobal32(address);
        (void)ir.LoadGlobal32(address);
        IR::Program program;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        SwitchOneEnvironment env;
        Shader::HostTranslateInfo host;
        Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
        INFO("offset " << offset);
        REQUIRE(program.info.storage_buffers_descriptors.size() == 1);
        REQUIRE(Count(program.info, Degradation::StorageTrackedWithoutBias) == (offset == 0x800 ? 2U : 0U));
        RequireOnly(program.info, {Degradation::StorageTrackedWithoutBias});
    }
}

TEST_CASE("A barrier inside conditional control flow that the host cannot keep is counted", "[degradations]") {
    for (const bool conditional : {false, true}) {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block entry{pool}, body{pool}, merge{pool};
        IR::IREmitter{body}.Barrier();
        IR::Program program;
        program.stage = Stage::Compute;
        program.blocks = {&entry, &body, &merge};
        using Type = IR::AbstractSyntaxNode::Type;
        program.syntax_list.push_back({{.block = &entry}, Type::Block});
        if (conditional) {
            IR::AbstractSyntaxNode node{};
            node.type = Type::If;
            node.data.if_node = {.cond = IR::U1{IR::Value{true}}, .body = &body, .merge = &merge};
            program.syntax_list.push_back(node);
        }
        program.syntax_list.push_back({{.block = &body}, Type::Block});
        if (conditional) {
            IR::AbstractSyntaxNode node{};
            node.type = Type::EndIf;
            node.data.end_if = {.merge = &merge};
            program.syntax_list.push_back(node);
        }
        program.syntax_list.push_back({{.block = &merge}, Type::Block});
        program.syntax_list.push_back({{}, Type::Return});
        Shader::Optimization::ConditionalBarrierPass(program);
        INFO("conditional " << conditional);
        REQUIRE(Count(program.info, Degradation::ConditionalBarrierRemoved) == (conditional ? 1U : 0U));
        RequireOnly(program.info, {Degradation::ConditionalBarrierRemoved});
    }
}

TEST_CASE("Dynamic texture arrays: the clamp of the index, and the cut at the host's limit, are counted",
          "[degradations]") {
    // Dynamic arrays of handles (bank 0, base 0x0 and 0x20, an index in R1 scaled by 8), with 16 sampled images per
    // stage: one array keeps its 16 elements; two share the limit and each is cut to 8.
    for (const u32 arrays : {1U, 2U}) {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        const IR::U32 index{ir.ShiftLeftLogical(ir.GetReg(IR::Reg::R1), ir.Imm32(3U))};
        for (u32 array = 0; array < arrays; ++array) {
            const IR::U32 handle{ir.GetCbuf(ir.Imm32(0U), ir.IAdd(ir.Imm32(array * 0x20U), index))};
            (void)ir.ImageSampleImplicitLod(handle, Coords2D(ir), {}, {}, {}, Info2D());
        }
        IR::Program program;
        program.stage = Stage::Fragment;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        class TextureEnvironment final : public EmptyEnvironment {
        public:
            u32 ReadCbufValue(u32, u32) override { return 0; } // the handles of the first elements
        } env;
        Shader::HostTranslateInfo host;
        host.max_per_stage_descriptor_sampled_images = 16;
        host.max_descriptor_set_sampled_images = 16;
        host.max_per_stage_resources = 1024;
        Shader::Optimization::TexturePass(env, program, host);
        INFO("arrays " << arrays);
        REQUIRE(program.info.texture_descriptors.size() == arrays);
        REQUIRE(program.info.texture_descriptors[0].count == (arrays == 1 ? 16U : 8U));
        REQUIRE(Count(program.info, Degradation::DynamicTextureIndexClamped) == arrays);
        REQUIRE(Count(program.info, Degradation::TextureArrayCapped) == (arrays == 1 ? 0U : 2U));
        RequireOnly(program.info, {Degradation::DynamicTextureIndexClamped, Degradation::TextureArrayCapped});
    }
}

TEST_CASE("Instructions the lowering passes rewrite for a host without the type are counted", "[degradations]") {
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    // Two of each, and a 32-bit instruction no pass changes.
    for (u32 copy = 0; copy < 2; ++copy) {
        const IR::F64 a{ir.FPConvert(64, ir.BitCast<IR::F32>(ir.GetReg(IR::Reg::R1)))};
        ir.SetReg(IR::Reg::R2, ir.BitCast<IR::U32>(IR::F32{ir.FPConvert(32, ir.FPAdd(a, a))}));
        const IR::F16 h{ir.FPConvert(16, ir.BitCast<IR::F32>(ir.GetReg(IR::Reg::R3)))};
        ir.SetReg(IR::Reg::R4, ir.BitCast<IR::U32>(IR::F32{ir.FPConvert(32, ir.FPAdd(h, h))}));
    }
    ir.SetReg(IR::Reg::R5, ir.IAdd(ir.GetReg(IR::Reg::R6), ir.Imm32(1U)));
    IR::Program program;
    program.blocks = {&block};
    program.post_order_blocks = {&block};
    Shader::Optimization::LowerFp64ToFp32(program);
    // Each copy: the two conversions and the add.
    REQUIRE(Count(program.info, Degradation::Fp64LoweredToFp32) == 6);
    Shader::Optimization::LowerFp16ToFp32(program);
    // Each copy: the 16-bit add and the two conversions with a 16-bit side (32 to 16, 16 to 32).
    REQUIRE(Count(program.info, Degradation::Fp16LoweredToFp32) == 6);
    RequireOnly(program.info, {Degradation::Fp64LoweredToFp32, Degradation::Fp16LoweredToFp32});

    Shader::ObjectPool<IR::Inst> pool64;
    IR::Block block64{pool64};
    IR::IREmitter ir64{block64};
    const IR::U64 wide{ir64.PackUint2x32(ir64.CompositeConstruct(ir64.GetReg(IR::Reg::R1), ir64.GetReg(IR::Reg::R2)))};
    const IR::U64 sum{ir64.IAdd(wide, wide)};
    ir64.SetReg(IR::Reg::R3, IR::U32{ir64.CompositeExtract(ir64.UnpackUint2x32(sum), 0)});
    IR::Program program64;
    program64.blocks = {&block64};
    program64.post_order_blocks = {&block64};
    Shader::Optimization::LowerInt64ToInt32(program64);
    // The pack, the add and the unpack.
    REQUIRE(Count(program64.info, Degradation::Int64LoweredToInt32) == 3);
    RequireOnly(program64.info, {Degradation::Int64LoweredToInt32});
}

// ---- SPIR-V backend ----

TEST_CASE("Loops guarded by the safety counter are counted", "[degradations]") {
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block entry{pool}, body{pool}, continue_block{pool}, merge{pool};
    IR::Program program;
    program.stage = Stage::Compute;
    program.workgroup_size = {32, 1, 1};
    program.blocks = {&entry, &body, &continue_block, &merge};
    program.post_order_blocks = {&merge, &continue_block, &body, &entry};
    using Type = IR::AbstractSyntaxNode::Type;
    program.syntax_list.push_back({{.block = &entry}, Type::Block});
    IR::AbstractSyntaxNode loop{};
    loop.type = Type::Loop;
    loop.data.loop = {.body = &body, .continue_block = &continue_block, .merge = &merge};
    program.syntax_list.push_back(loop);
    program.syntax_list.push_back({{.block = &body}, Type::Block});
    program.syntax_list.push_back({{.block = &continue_block}, Type::Block});
    IR::AbstractSyntaxNode repeat{};
    repeat.type = Type::Repeat;
    repeat.data.repeat = {.cond = IR::U1{IR::Value{false}}, .loop_header = &body, .merge = &merge};
    program.syntax_list.push_back(repeat);
    program.syntax_list.push_back({{.block = &merge}, Type::Block});
    program.syntax_list.push_back({{}, Type::Return});
    EmptyEnvironment env;
    Shader::Optimization::CollectShaderInfoPass(env, program);
    // Settings::values.disable_shader_loop_safety_checks is false by default: the guard is on.
    (void)Shader::Backend::SPIRV::EmitSPIRV(FullProfile(), program);
    REQUIRE(Count(program.info, Degradation::LoopSafetyGuard) == 1);
    RequireOnly(program.info, {Degradation::LoopSafetyGuard});
}

TEST_CASE("Float controls the host lacks or cannot express are counted", "[degradations]") {
    struct Case {
        const char* what;
        std::function<void(Shader::Profile&, Shader::Info&)> set;
        Degradation expected;
    };
    const Case cases[]{
        {"fp32 flush and preserve", [](Shader::Profile&, Shader::Info& info) {
             info.uses_fp32_denorms_flush = info.uses_fp32_denorms_preserve = true;
         }, Degradation::Fp32DenormFlushAndPreserve},
        {"fp32 preserve without support", [](Shader::Profile& profile, Shader::Info& info) {
             info.uses_fp32_denorms_preserve = true;
             profile.support_fp32_denorm_preserve = false;
         }, Degradation::Fp32DenormPreserveUnsupported},
        {"fp16 flush and preserve", [](Shader::Profile&, Shader::Info& info) {
             info.uses_fp16_denorms_flush = info.uses_fp16_denorms_preserve = true;
         }, Degradation::Fp16DenormFlushAndPreserve},
        {"fp16 preserve without support", [](Shader::Profile& profile, Shader::Info& info) {
             info.uses_fp16_denorms_preserve = true;
             profile.support_fp16_denorm_preserve = false;
         }, Degradation::Fp16DenormPreserveUnsupported},
        {"fp16 mode without separate behavior", [](Shader::Profile& profile, Shader::Info& info) {
             info.uses_fp16_denorms_flush = true;
             profile.support_separate_denorm_behavior = false;
         }, Degradation::Fp16DenormModeSkipped},
        {"broken fp16 controls with fp16 (M-1)", [](Shader::Profile& profile, Shader::Info& info) {
             info.uses_fp16 = true;
             profile.has_broken_fp16_float_controls = true;
         }, Degradation::SignedZeroInfNanNotPreserved},
    };
    for (const Case& test : cases) {
        for (const bool degrade : {false, true}) {
            Emission emission;
            emission.build = [](IR::IREmitter& ir, IR::Block&) { ir.Barrier(); };
            if (degrade) {
                emission.prepare = [&](IR::Program& program) { test.set(emission.profile, program.info); };
            }
            const Shader::Info info{Emit(emission)};
            INFO(test.what << " degrade " << degrade);
            REQUIRE(Count(info, test.expected) == (degrade ? 1U : 0U));
            RequireOnly(info, {test.expected});
        }
    }
}

TEST_CASE("Centroid reads of fragment builtins taken at the center are counted", "[degradations]") {
    for (const auto sample : {IR::AttributeSample::Default, IR::AttributeSample::Centroid}) {
        Emission emission;
        emission.stage = Stage::Fragment;
        emission.build = [sample](IR::IREmitter& ir, IR::Block&) {
            const IR::F32 w{ir.GetAttribute(IR::Attribute::PositionW, ir.Imm32(0U), sample)};
            const IR::F32 x{ir.GetAttribute(IR::Attribute::PositionX, ir.Imm32(0U), sample)};
            const IR::F32 y{ir.GetAttribute(IR::Attribute::PositionY, ir.Imm32(0U), sample)};
            ir.SetFragColor(0, 0, ir.FPAdd(w, ir.FPAdd(x, y)));
        };
        const Shader::Info info{Emit(emission)};
        const bool centroid{sample == IR::AttributeSample::Centroid};
        REQUIRE(Count(info, Degradation::CentroidPositionWAtCenter) == (centroid ? 1U : 0U));
        REQUIRE(Count(info, Degradation::CentroidBuiltinAtCenter) == (centroid ? 2U : 0U));
        RequireOnly(info, {Degradation::CentroidPositionWAtCenter, Degradation::CentroidBuiltinAtCenter});
    }
}

TEST_CASE("Lane operations in a fragment stage without subgroups are counted", "[degradations]") {
    for (const bool supported : {true, false}) {
        Emission emission;
        emission.stage = Stage::Fragment;
        if (!supported) {
            emission.profile.supported_subgroup_stages &= ~(1U << static_cast<u32>(Stage::Fragment));
        }
        emission.build = [](IR::IREmitter& ir, IR::Block&) {
            const IR::U1 odd{ir.INotEqual(ir.BitwiseAnd(ir.GetReg(IR::Reg::R1), ir.Imm32(1U)), ir.Imm32(0U))};
            ir.SetFragColor(0, 0, IR::F32{ir.Select(ir.VoteAll(odd), ir.Imm32(1.0f), ir.Imm32(0.0f))});
        };
        const Shader::Info info{Emit(emission)};
        INFO("supported " << supported);
        REQUIRE(Count(info, Degradation::SingleLaneSubgroupForm) == (supported ? 0U : 1U));
        RequireOnly(info, {Degradation::SingleLaneSubgroupForm, Degradation::UndefinedU32});
    }
}

TEST_CASE("A barrier of a program that writes device memory is counted (M-3)", "[degradations]") {
    for (const bool writes : {false, true}) {
        Emission emission;
        emission.build = [](IR::IREmitter& ir, IR::Block&) {
            ir.Barrier();
            ir.Barrier();
        };
        emission.prepare = [writes](IR::Program& program) { program.info.stores_global_memory = writes; };
        const Shader::Info info{Emit(emission)};
        INFO("writes " << writes);
        REQUIRE(Count(info, Degradation::BarrierWithoutDeviceMemory) == (writes ? 2U : 0U));
        RequireOnly(info, {Degradation::BarrierWithoutDeviceMemory});
    }
}

TEST_CASE("Texture offsets the operation cannot take and gather offsets that are not immediate are counted",
          "[degradations]") {
    for (const bool runtime : {false, true}) {
        Emission emission;
        emission.stage = Stage::Fragment;
        emission.build = [runtime](IR::IREmitter& ir, IR::Block& block) {
            const IR::Value offset{runtime ? ir.CompositeConstruct(ir.GetReg(IR::Reg::R1), ir.Imm32(0U))
                                           : ir.CompositeConstruct(ir.Imm32(1U), ir.Imm32(0U))};
            (void)ir.ImageSampleImplicitLod(ir.Imm32(0U), Coords2D(ir), {}, offset, {}, Info2D());
            LastInst(block)->ReplaceOpcode(IR::Opcode::ImageSampleImplicitLod);
            LastInst(block)->SetArg(0, IR::Value{});
            // A gather with two offsets (PTP): all immediate, or one register.
            const IR::Value first{ir.CompositeConstruct(ir.Imm32(0U), ir.Imm32(1U), ir.Imm32(0U), ir.Imm32(1U))};
            const IR::Value second{runtime ? ir.CompositeConstruct(ir.GetReg(IR::Reg::R2), ir.Imm32(1U), ir.Imm32(0U),
                                                                   ir.Imm32(1U))
                                           : first};
            (void)ir.ImageGather(ir.Imm32(0U), Coords2D(ir), first, second, Info2D());
            LastInst(block)->ReplaceOpcode(IR::Opcode::ImageGather);
            LastInst(block)->SetArg(0, IR::Value{});
            ir.SetFragColor(0, 0, ir.Imm32(1.0f));
        };
        emission.prepare = [](IR::Program& program) { AddTexture(program, 1); };
        const Shader::Info info{Emit(emission)};
        INFO("runtime " << runtime);
        REQUIRE(Count(info, Degradation::TextureOffsetDropped) == (runtime ? 1U : 0U));
        REQUIRE(Count(info, Degradation::GatherOffsetsIgnored) == (runtime ? 1U : 0U));
        RequireOnly(info, {Degradation::TextureOffsetDropped, Degradation::GatherOffsetsIgnored,
                           Degradation::UndefinedU32});
    }
}

TEST_CASE("The bias of an implicit-LOD sample outside the fragment stage is counted (M-8)", "[degradations]") {
    for (const bool bias : {false, true}) {
        Emission emission;
        emission.build = [bias](IR::IREmitter& ir, IR::Block& block) {
            const IR::Value color{
                ir.ImageSampleImplicitLod(ir.Imm32(0U), Coords2D(ir), bias ? ir.Imm32(1.0f) : IR::F32{}, {}, {},
                                          Info2D(bias))};
            LastInst(block)->ReplaceOpcode(IR::Opcode::ImageSampleImplicitLod);
            LastInst(block)->SetArg(0, IR::Value{});
            ir.WriteShared(32, ir.Imm32(0U), ir.BitCast<IR::U32>(IR::F32{ir.CompositeExtract(color, 0)}));
        };
        emission.prepare = [](IR::Program& program) {
            AddTexture(program, 1);
            program.shared_memory_size = 4;
        };
        const Shader::Info info{Emit(emission)};
        INFO("bias " << bias);
        REQUIRE(Count(info, Degradation::ImplicitLodBiasDropped) == (bias ? 1U : 0U));
        RequireOnly(info, {Degradation::ImplicitLodBiasDropped});
    }
}

TEST_CASE("A dynamic texture index without the NonUniform decoration is counted", "[degradations]") {
    for (const bool supported : {true, false}) {
        Emission emission;
        emission.stage = Stage::Fragment;
        emission.profile.support_sampled_image_array_nonuniform_indexing = supported;
        emission.build = [](IR::IREmitter& ir, IR::Block& block) {
            const IR::Value color{
                ir.ImageSampleImplicitLod(ir.Imm32(0U), Coords2D(ir), {}, {}, {}, Info2D())};
            LastInst(block)->ReplaceOpcode(IR::Opcode::ImageSampleImplicitLod);
            LastInst(block)->SetArg(0, ir.GetReg(IR::Reg::R1));
            ir.SetFragColor(0, 0, IR::F32{ir.CompositeExtract(color, 0)});
        };
        emission.prepare = [](IR::Program& program) { AddTexture(program, 4); };
        const Shader::Info info{Emit(emission)};
        INFO("supported " << supported);
        REQUIRE(Count(info, Degradation::NonUniformDecorationOmitted) == (supported ? 0U : 1U));
        RequireOnly(info, {Degradation::NonUniformDecorationOmitted, Degradation::UndefinedU32});
    }
}

TEST_CASE("A typeless image read on a host that cannot read without a format is counted", "[degradations]") {
    for (const bool supported : {true, false}) {
        Emission emission;
        emission.profile.support_typeless_image_loads = supported;
        emission.build = [](IR::IREmitter& ir, IR::Block& block) {
            IR::TextureInstInfo info{Info2D()};
            info.image_format.Assign(Shader::ImageFormat::Typeless);
            const IR::Value texel{ir.ImageRead(ir.Imm32(0U), ir.CompositeConstruct(ir.Imm32(0U), ir.Imm32(0U)), info)};
            LastInst(block)->ReplaceOpcode(IR::Opcode::ImageRead);
            LastInst(block)->SetArg(0, IR::Value{});
            ir.WriteShared(32, ir.Imm32(0U), IR::U32{ir.CompositeExtract(texel, 0)});
        };
        emission.prepare = [](IR::Program& program) {
            program.shared_memory_size = 4;
            program.info.image_descriptors.push_back(Shader::ImageDescriptor{
                .type = Shader::TextureType::Color2D,
                .format = Shader::ImageFormat::Typeless,
                .is_written = false,
                .is_read = true,
                .is_integer = true,
                .cbuf_index = 0,
                .cbuf_offset = 0x100,
                .count = 1,
                .size_shift = 3,
            });
        };
        const Shader::Info info{Emit(emission)};
        INFO("supported " << supported);
        REQUIRE(Count(info, Degradation::TypelessImageReadNull) == (supported ? 0U : 1U));
        RequireOnly(info, {Degradation::TypelessImageReadNull});
    }
}

TEST_CASE("A demote emitted as a kill is counted", "[degradations]") {
    for (const bool supported : {true, false}) {
        Emission emission;
        emission.stage = Stage::Fragment;
        emission.profile.support_demote_to_helper_invocation = supported;
        emission.build = [](IR::IREmitter& ir, IR::Block&) { ir.DemoteToHelperInvocation(); };
        const Shader::Info info{Emit(emission)};
        INFO("supported " << supported);
        REQUIRE(Count(info, Degradation::DemoteAsKill) == (supported ? 0U : 1U));
        RequireOnly(info, {Degradation::DemoteAsKill});
    }
}

TEST_CASE("Output stores the host cannot write are counted", "[degradations]") {
    struct Case {
        const char* what;
        IR::Attribute attribute;
        std::function<void(Shader::Profile&)> unsupport;
        Degradation expected;
    };
    const Case cases[]{
        {"clip distance past the host's", IR::Attribute::ClipDistance5,
         [](Shader::Profile& profile) { profile.max_user_clip_distances = 4; }, Degradation::ClipDistanceStoreDropped},
        {"layer outside geometry", IR::Attribute::Layer,
         [](Shader::Profile& profile) { profile.support_viewport_index_layer_non_geometry = false; },
         Degradation::LayerStoreDropped},
        {"viewport index without multi viewport", IR::Attribute::ViewportIndex,
         [](Shader::Profile& profile) { profile.support_multi_viewport = false; },
         Degradation::ViewportIndexStoreDropped},
        {"viewport index outside geometry", IR::Attribute::ViewportIndex,
         [](Shader::Profile& profile) { profile.support_viewport_index_layer_non_geometry = false; },
         Degradation::ViewportIndexStoreDropped},
        {"viewport mask", IR::Attribute::ViewportMask,
         [](Shader::Profile& profile) { profile.support_viewport_mask = false; }, Degradation::ViewportMaskStoreDropped},
    };
    for (const Case& test : cases) {
        for (const bool supported : {true, false}) {
            Emission emission;
            emission.stage = Stage::VertexB;
            if (!supported) {
                test.unsupport(emission.profile);
            }
            const IR::Attribute attribute{test.attribute};
            emission.build = [attribute](IR::IREmitter& ir, IR::Block&) {
                const IR::F32 value{attribute == IR::Attribute::Layer || attribute == IR::Attribute::ViewportIndex ||
                                            attribute == IR::Attribute::ViewportMask
                                        ? ir.BitCast<IR::F32>(ir.Imm32(1U))
                                        : ir.Imm32(1.0f)};
                ir.SetAttribute(attribute, value, ir.Imm32(0U));
            };
            const Shader::Info info{Emit(emission)};
            INFO(test.what << " supported " << supported);
            REQUIRE(Count(info, test.expected) == (supported ? 0U : 1U));
            RequireOnly(info, {test.expected});
        }
    }
}

TEST_CASE("Geometry passthrough without support and streams that are not immediate are counted", "[degradations]") {
    for (const bool degrade : {false, true}) {
        Emission emission;
        emission.stage = Stage::Geometry;
        emission.profile.support_geometry_shader_passthrough = !degrade;
        emission.build = [degrade](IR::IREmitter& ir, IR::Block&) {
            ir.EmitVertex(degrade ? ir.GetReg(IR::Reg::R1) : ir.Imm32(1U));
            ir.EndPrimitive(ir.Imm32(1U));
        };
        emission.prepare = [](IR::Program& program) { program.is_geometry_passthrough = true; };
        const Shader::Info info{Emit(emission)};
        INFO("degrade " << degrade);
        REQUIRE(Count(info, Degradation::GeometryPassthroughUnsupported) == (degrade ? 1U : 0U));
        REQUIRE(Count(info, Degradation::GeometryStreamNotImmediate) == (degrade ? 1U : 0U));
        RequireOnly(info, {Degradation::GeometryPassthroughUnsupported, Degradation::GeometryStreamNotImmediate,
                           Degradation::UndefinedU32});
    }
}

TEST_CASE("System values the backend does not have are counted", "[degradations]") {
    for (const Stage stage : {Stage::Geometry, Stage::Compute}) {
        Emission emission;
        emission.stage = stage;
        emission.build = [stage](IR::IREmitter& ir, IR::Block&) {
            IR::U32 value{ir.InvocationInfo()};
            if (stage == Stage::Compute) {
                value = ir.IAdd(value, ir.IAdd(ir.SR_WScaleFactorXY(), ir.SR_WScaleFactorZ()));
            }
            ir.WriteShared(32, ir.Imm32(0U), value);
        };
        emission.prepare = [](IR::Program& program) { program.shared_memory_size = 4; };
        const Shader::Info info{Emit(emission)};
        // Geometry: invocation info is real. Compute: it and the two W scale factors are constants.
        REQUIRE(Count(info, Degradation::SystemValueStubbed) == (stage == Stage::Compute ? 3U : 0U));
        RequireOnly(info, {Degradation::SystemValueStubbed});
    }
}

TEST_CASE("Indexed attribute access, whose unmatched index reads zero, is counted (M-9)", "[degradations]") {
    for (const bool indexed : {false, true}) {
        Emission emission;
        emission.stage = Stage::VertexB;
        emission.build = [indexed](IR::IREmitter& ir, IR::Block&) {
            const IR::F32 value{indexed ? ir.GetAttributeIndexed(ir.GetReg(IR::Reg::R1))
                                        : ir.GetAttribute(IR::Attribute::Generic0X)};
            ir.SetAttribute(IR::Attribute::PositionX, value, ir.Imm32(0U));
        };
        const Shader::Info info{Emit(emission)};
        INFO("indexed " << indexed);
        REQUIRE(Count(info, Degradation::IndexedAttributeAccess) == (indexed ? 1U : 0U));
        RequireOnly(info, {Degradation::IndexedAttributeAccess, Degradation::UndefinedU32});
    }
}

TEST_CASE("64-bit storage atomics on a host without the support are counted", "[degradations]") {
    // Three hosts: int64 atomics (the control), none (a load and a store), and no descriptor aliasing either (zero, no
    // write).
    for (const u32 host : {0U, 1U, 2U}) {
        Emission emission;
        emission.profile.support_int64_atomics = host == 0;
        emission.profile.support_descriptor_aliasing = host != 2;
        emission.build = [](IR::IREmitter& ir, IR::Block& block) {
            const IR::U64 value{ir.PackUint2x32(ir.CompositeConstruct(ir.GetReg(IR::Reg::R1), ir.Imm32(0U)))};
            const auto atomic = block.PrependNewInst(block.end(), IR::Opcode::StorageAtomicIAdd64,
                                                     {ir.Imm32(0U), ir.Imm32(8U), value});
            ir.WriteShared(64, ir.Imm32(0U), ir.UnpackUint2x32(IR::U64{IR::Value{&*atomic}}));
        };
        emission.prepare = [](IR::Program& program) {
            program.shared_memory_size = 8;
            program.info.storage_buffers_descriptors.push_back(Shader::StorageBufferDescriptor{
                .cbuf_index = 0, .cbuf_offset = 0x110, .count = 1, .is_written = true});
        };
        const Shader::Info info{Emit(emission)};
        INFO("host " << host);
        REQUIRE(Count(info, Degradation::Atomic64NotAtomic) == (host == 1 ? 1U : 0U));
        REQUIRE(Count(info, Degradation::AtomicWithoutDescriptorAliasing) == (host == 2 ? 1U : 0U));
        RequireOnly(info, {Degradation::Atomic64NotAtomic, Degradation::AtomicWithoutDescriptorAliasing,
                           Degradation::UndefinedU32});
    }
}

TEST_CASE("Global memory on a host without int64 is counted", "[degradations]") {
    for (const bool supported : {true, false}) {
        Emission emission;
        emission.profile.support_int64 = supported;
        emission.lower_int64 = !supported;
        emission.build = [](IR::IREmitter& ir, IR::Block&) {
            const IR::U64 address{
                ir.PackUint2x32(ir.CompositeConstruct(ir.GetReg(IR::Reg::R1), ir.GetReg(IR::Reg::R2)))};
            ir.WriteShared(32, ir.Imm32(0U), ir.LoadGlobal32(address));
            ir.WriteGlobal32(address, ir.Imm32(1U));
        };
        emission.prepare = [](IR::Program& program) { program.shared_memory_size = 4; };
        const Shader::Info info{Emit(emission)};
        INFO("supported " << supported);
        REQUIRE(Count(info, Degradation::GlobalMemoryWithoutInt64) == (supported ? 0U : 2U));
        RequireOnly(info, {Degradation::GlobalMemoryWithoutInt64, Degradation::Int64LoweredToInt32,
                           Degradation::UndefinedU32});
    }
}

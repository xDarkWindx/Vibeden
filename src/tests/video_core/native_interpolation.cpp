// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <spirv/unified1/GLSL.std.450.h>
#include "shader_recompiler/backend/spirv/spirv_emit_context.h"
#include "shader_recompiler/degradation.h"
#include "shader_recompiler/backend/spirv/emit_spirv_instructions.h"
#include "shader_recompiler/frontend/ir/ir_emitter.h"

namespace {
/// What the interpolation cases read back from an assembled module.
struct ParsedModule {
    std::unordered_map<u32, u32> builtins;      ///< variable id -> BuiltIn it is decorated with
    std::unordered_map<u32, u32> chain_bases;   ///< access chain id -> its base id
    std::vector<u32> interpolants;              ///< pointer operand of every InterpolateAt* call
    std::vector<u32> loaded_pointers;           ///< pointer operand of every OpLoad
    bool interpolation_capability{};

    /// The variable a pointer is derived from, through any number of access chains.
    u32 Root(u32 pointer) const {
        for (auto it = chain_bases.find(pointer); it != chain_bases.end(); it = chain_bases.find(pointer)) {
            pointer = it->second;
        }
        return pointer;
    }
    size_t LoadsOf(u32 variable) const {
        size_t count = 0;
        for (const u32 pointer : loaded_pointers) count += Root(pointer) == variable;
        return count;
    }
    size_t LoadsOfBuiltin(spv::BuiltIn builtin) const {
        size_t count = 0;
        for (const u32 pointer : loaded_pointers) {
            const auto it = builtins.find(Root(pointer));
            count += it != builtins.end() && it->second == static_cast<u32>(builtin);
        }
        return count;
    }
};

ParsedModule Parse(const std::vector<u32>& binary) {
    ParsedModule module;
    for (size_t at = 5; at < binary.size();) {
        const u32 count = binary[at] >> 16;
        REQUIRE(count != 0);
        REQUIRE(at + count <= binary.size());
        const auto op = static_cast<spv::Op>(binary[at] & 0xffff);
        if (op == spv::Op::OpCapability &&
            binary[at + 1] == static_cast<u32>(spv::Capability::InterpolationFunction)) {
            module.interpolation_capability = true;
        }
        if (op == spv::Op::OpDecorate && binary[at + 2] == static_cast<u32>(spv::Decoration::BuiltIn)) {
            module.builtins[binary[at + 1]] = binary[at + 3];
        }
        if (op == spv::Op::OpAccessChain) module.chain_bases[binary[at + 2]] = binary[at + 3];
        if (op == spv::Op::OpLoad) module.loaded_pointers.push_back(binary[at + 3]);
        if (op == spv::Op::OpExtInst &&
            (binary[at + 4] == GLSLstd450InterpolateAtCentroid || binary[at + 4] == GLSLstd450InterpolateAtSample ||
             binary[at + 4] == GLSLstd450InterpolateAtOffset)) {
            module.interpolants.push_back(binary[at + 5]);
        }
        at += count;
    }
    return module;
}

void WriteModule(const std::vector<u32>& binary, const std::string& name) {
    if (const char* out = std::getenv("NATIVE_IPA_SPIRV_OUT")) {
        std::filesystem::create_directories(out);
        std::ofstream file(std::filesystem::path(out) / name, std::ios::binary);
        file.write(reinterpret_cast<const char*>(binary.data()), binary.size() * sizeof(u32));
        REQUIRE(file.good());
    }
}
} // namespace

// Vulkan has no centroid FragCoord and no reference compiler applies interpolateAt* to a builtin: the
// NVIDIA driver crashed creating pipelines that did (ocarina-plan.md O0.19.2). A centroid read of the
// position is a counted load; only the user varying keeps the interpolation function.
TEST_CASE("Native centroid SPIRV interpolates only the generic and loads the fragment position", "[native-shader][native-interpolation]") {
    namespace IR = Shader::IR;
    namespace SPV = Shader::Backend::SPIRV;
    for (bool centroid : {false, true}) for (bool flat : {false, true}) {
        Shader::Profile profile{};
        Shader::RuntimeInfo runtime{};
        runtime.generic_input_types[13] = Shader::AttributeType::Float;
        runtime.previous_stage_stores.Set(static_cast<IR::Attribute>(84));
        IR::Program program{};
        program.stage = Shader::Stage::Fragment;
        program.info.loads.Set(static_cast<IR::Attribute>(84));
        program.info.loads.Set(IR::Attribute::PositionW);
        program.info.loads.Set(IR::Attribute::PositionX);
        program.info.interpolation[13] = flat ? Shader::Interpolation::Flat : Shader::Interpolation::Smooth;
        Shader::Backend::Bindings bindings;
        SPV::EmitContext ctx{profile, runtime, program, bindings};
        ctx.SetMemoryModel(spv::AddressingModel::Logical, spv::MemoryModel::GLSL450);
        const auto function = ctx.OpFunction(ctx.void_id, spv::FunctionControlMask::MaskNone, ctx.TypeFunction(ctx.void_id));
        ctx.AddLabel(ctx.OpLabel());
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool}; IR::IREmitter ir{block};
        const auto sample = centroid ? IR::AttributeSample::Centroid : IR::AttributeSample::Default;
        auto input = ir.GetAttribute(static_cast<IR::Attribute>(84), ir.Imm32(0), sample);
        auto w = ir.GetAttribute(IR::Attribute::PositionW, ir.Imm32(0), sample);
        SPV::EmitGetAttribute(ctx, input.Inst(), static_cast<IR::Attribute>(84), ctx.u32_zero_value);
        SPV::EmitGetAttribute(ctx, w.Inst(), IR::Attribute::PositionW, ctx.u32_zero_value);
        // X is counted with the other builtin reads; only W has the apart counter.
        auto x = ir.GetAttribute(IR::Attribute::PositionX, ir.Imm32(0), sample);
        SPV::EmitGetAttribute(ctx, x.Inst(), IR::Attribute::PositionX, ctx.u32_zero_value);
        ctx.OpReturn(); ctx.OpFunctionEnd();
        ctx.AddEntryPoint(spv::ExecutionModel::Fragment, function, "main", ctx.interfaces);
        ctx.AddExecutionMode(function, spv::ExecutionMode::OriginUpperLeft);
        const auto binary = ctx.Assemble();
        const ParsedModule module = Parse(binary);
        const bool interpolated = centroid && !flat;
        REQUIRE(module.interpolation_capability == interpolated);
        REQUIRE(module.interpolants.size() == (interpolated ? 1u : 0u));
        if (interpolated) {
            REQUIRE(module.Root(module.interpolants.front()) == ctx.input_generics[13].id.value);
        }
        // No interpolation function reaches a builtin, judged by the module's own decorations.
        for (const u32 interpolant : module.interpolants) {
            REQUIRE_FALSE(module.builtins.contains(module.Root(interpolant)));
        }
        REQUIRE(module.builtins.at(ctx.input_position.value) == static_cast<u32>(spv::BuiltIn::FragCoord));
        REQUIRE(module.LoadsOf(ctx.input_position.value) == 2);
        REQUIRE(Shader::DegradationCount(program.info, Shader::Degradation::CentroidPositionWAtCenter) == (centroid ? 1u : 0u));
        REQUIRE(Shader::DegradationCount(program.info, Shader::Degradation::CentroidBuiltinAtCenter) == (centroid ? 1u : 0u));
        WriteModule(binary, std::string(centroid ? "centroid" : "center") + (flat ? "-flat.spv" : "-smooth.spv"));
    }
}

TEST_CASE("Native centroid SPIRV loads PointCoord without an interpolation function", "[native-shader][native-interpolation]") {
    namespace IR = Shader::IR;
    namespace SPV = Shader::Backend::SPIRV;
    for (bool centroid : {false, true}) {
        Shader::Profile profile{};
        Shader::RuntimeInfo runtime{};
        IR::Program program{};
        program.stage = Shader::Stage::Fragment;
        program.info.loads.Set(IR::Attribute::PointSpriteS);
        program.info.loads.Set(IR::Attribute::PointSpriteT);
        Shader::Backend::Bindings bindings;
        SPV::EmitContext ctx{profile, runtime, program, bindings};
        ctx.SetMemoryModel(spv::AddressingModel::Logical, spv::MemoryModel::GLSL450);
        const auto function = ctx.OpFunction(ctx.void_id, spv::FunctionControlMask::MaskNone, ctx.TypeFunction(ctx.void_id));
        ctx.AddLabel(ctx.OpLabel());
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool}; IR::IREmitter ir{block};
        const auto sample = centroid ? IR::AttributeSample::Centroid : IR::AttributeSample::Default;
        auto s = ir.GetAttribute(IR::Attribute::PointSpriteS, ir.Imm32(0), sample);
        auto t = ir.GetAttribute(IR::Attribute::PointSpriteT, ir.Imm32(0), sample);
        SPV::EmitGetAttribute(ctx, s.Inst(), IR::Attribute::PointSpriteS, ctx.u32_zero_value);
        SPV::EmitGetAttribute(ctx, t.Inst(), IR::Attribute::PointSpriteT, ctx.u32_zero_value);
        ctx.OpReturn(); ctx.OpFunctionEnd();
        ctx.AddEntryPoint(spv::ExecutionModel::Fragment, function, "main", ctx.interfaces);
        ctx.AddExecutionMode(function, spv::ExecutionMode::OriginUpperLeft);
        const auto binary = ctx.Assemble();
        const ParsedModule module = Parse(binary);
        REQUIRE_FALSE(module.interpolation_capability);
        REQUIRE(module.interpolants.empty());
        REQUIRE(module.LoadsOfBuiltin(spv::BuiltIn::PointCoord) == 2);
        REQUIRE(Shader::DegradationCount(program.info, Shader::Degradation::CentroidBuiltinAtCenter) == (centroid ? 2u : 0u));
        REQUIRE(Shader::DegradationCount(program.info, Shader::Degradation::CentroidPositionWAtCenter) == 0);
        WriteModule(binary, centroid ? "centroid-pointcoord.spv" : "center-pointcoord.spv");
    }
}

// The builtin branch must not swallow the stage refusal: outside a fragment input a centroid read has
// no meaning, and turning it into a counted load would hide that.
TEST_CASE("Native centroid SPIRV still refuses a centroid position read outside the fragment stage", "[native-shader][native-interpolation]") {
    namespace IR = Shader::IR;
    namespace SPV = Shader::Backend::SPIRV;
    for (const Shader::Stage stage : {Shader::Stage::VertexB, Shader::Stage::Geometry, Shader::Stage::TessellationEval}) {
        Shader::Profile profile{};
        Shader::RuntimeInfo runtime{};
        IR::Program program{};
        program.stage = stage;
        program.info.loads.Set(IR::Attribute::PositionW);
        Shader::Backend::Bindings bindings;
        SPV::EmitContext ctx{profile, runtime, program, bindings};
        ctx.SetMemoryModel(spv::AddressingModel::Logical, spv::MemoryModel::GLSL450);
        ctx.OpFunction(ctx.void_id, spv::FunctionControlMask::MaskNone, ctx.TypeFunction(ctx.void_id));
        ctx.AddLabel(ctx.OpLabel());
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool}; IR::IREmitter ir{block};
        auto centroid_w = ir.GetAttribute(IR::Attribute::PositionW, ir.Imm32(0), IR::AttributeSample::Centroid);
        REQUIRE_THROWS_AS(SPV::EmitGetAttribute(ctx, centroid_w.Inst(), IR::Attribute::PositionW, ctx.u32_zero_value),
                          Shader::NotImplementedException);
        REQUIRE(Shader::DegradationCount(program.info, Shader::Degradation::CentroidPositionWAtCenter) == 0);
        auto center_w = ir.GetAttribute(IR::Attribute::PositionW, ir.Imm32(0), IR::AttributeSample::Default);
        REQUIRE_NOTHROW(SPV::EmitGetAttribute(ctx, center_w.Inst(), IR::Attribute::PositionW, ctx.u32_zero_value));
    }
}

// TEST-B1: the GLSL emitter exists only in a build with ENABLE_OPENGL (src/tests/CMakeLists.txt defines this then).
#ifdef VIBEDEN_TEST_HAS_GLSL_BACKEND
#include "shader_recompiler/backend/glsl/glsl_emit_context.h"
#include "shader_recompiler/backend/glsl/emit_glsl_instructions.h"

TEST_CASE("Native centroid GLSL samples a varying vector and explicitly refuses builtin locations", "[native-shader][native-interpolation]") {
    namespace IR = Shader::IR;
    namespace GLSL = Shader::Backend::GLSL;
    for (bool centroid : {false, true}) for (bool flat : {false, true}) {
        Shader::Profile profile{}; Shader::RuntimeInfo runtime{};
        runtime.previous_stage_stores.Set(static_cast<IR::Attribute>(84));
        IR::Program program{}; program.stage=Shader::Stage::Fragment;
        program.info.loads.Set(static_cast<IR::Attribute>(84));
        program.info.loads.Set(IR::Attribute::PositionW);
        program.info.interpolation[13] = flat ? Shader::Interpolation::Flat : Shader::Interpolation::Smooth;
        Shader::Backend::Bindings bindings;
        GLSL::EmitContext ctx{program, bindings, profile, runtime};
        Shader::ObjectPool<IR::Inst> pool; IR::Block block{pool}; IR::IREmitter ir{block};
        const auto sample = centroid ? IR::AttributeSample::Centroid : IR::AttributeSample::Default;
        auto input=ir.GetAttribute(static_cast<IR::Attribute>(84),ir.Imm32(0),sample);
        GLSL::EmitGetAttribute(ctx,*input.Inst(),static_cast<IR::Attribute>(84),"0");
        REQUIRE((ctx.code.find("interpolateAtCentroid(in_attr13).x") != std::string::npos) == (centroid && !flat));
        auto w=ir.GetAttribute(IR::Attribute::PositionW,ir.Imm32(0),sample);
        if (centroid) REQUIRE_THROWS_AS(GLSL::EmitGetAttribute(ctx,*w.Inst(),IR::Attribute::PositionW,"0"),Shader::NotImplementedException);
        else REQUIRE_NOTHROW(GLSL::EmitGetAttribute(ctx,*w.Inst(),IR::Attribute::PositionW,"0"));
    }
}
#endif // VIBEDEN_TEST_HAS_GLSL_BACKEND

// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <spirv/unified1/GLSL.std.450.h>
#include "shader_recompiler/backend/spirv/spirv_emit_context.h"
#include "shader_recompiler/backend/spirv/emit_spirv_instructions.h"
#include "shader_recompiler/frontend/ir/ir_emitter.h"

TEST_CASE("Native centroid SPIRV preserves generic and reciprocal W locations and flat inputs", "[native-shader][native-interpolation]") {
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
        ctx.OpReturn(); ctx.OpFunctionEnd();
        ctx.AddEntryPoint(spv::ExecutionModel::Fragment, function, "main", ctx.interfaces);
        ctx.AddExecutionMode(function, spv::ExecutionMode::OriginUpperLeft);
        const auto binary = ctx.Assemble();
        std::unordered_map<u32,u32> pointers;
        std::vector<u32> sampled;
        bool capability{};
        for (size_t at = 5; at < binary.size();) {
            const u32 count = binary[at] >> 16;
            REQUIRE(count != 0);
            REQUIRE(at + count <= binary.size());
            const auto op = static_cast<spv::Op>(binary[at] & 0xffff);
            if (op == spv::Op::OpCapability && binary[at+1] == static_cast<u32>(spv::Capability::InterpolationFunction)) capability=true;
            if (op == spv::Op::OpAccessChain) pointers[binary[at+2]]=binary[at+3];
            if (op == spv::Op::OpExtInst && binary[at+4] == GLSLstd450InterpolateAtCentroid) sampled.push_back(binary[at+5]);
            at += count;
        }
        REQUIRE(capability == centroid);
        REQUIRE(sampled.size() == (centroid ? (flat ? 1 : 2) : 0));
        if (centroid) {
            REQUIRE(pointers.at(sampled.back()) == ctx.input_position.value);
            if (!flat) REQUIRE(pointers.at(sampled.front()) == ctx.input_generics[13].id.value);
        }
        if (const char* out = std::getenv("NATIVE_IPA_SPIRV_OUT")) {
            std::filesystem::create_directories(out);
            const auto path = std::filesystem::path(out) / (std::string(centroid ? "centroid" : "center")+(flat ? "-flat.spv" : "-smooth.spv"));
            std::ofstream file(path,std::ios::binary);
            file.write(reinterpret_cast<const char*>(binary.data()),binary.size()*sizeof(u32));
            REQUIRE(file.good());
        }
    }
}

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

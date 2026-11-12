// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// S15.44 P6: prints the size and a hash of the SPIR-V words of a vertex, a geometry and a fragment program with no mesh
// program around them. run.sh builds it against the current tree and against a base commit and compares the output: the
// task and mesh branches must not change any other stage's module.
#include <cstdio>
#include <vector>

#include "shader_recompiler/backend/bindings.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/ir_emitter.h"
#include "shader_recompiler/frontend/ir/program.h"
#include "shader_recompiler/profile.h"
#include "shader_recompiler/runtime_info.h"

namespace IR = Shader::IR;

static void Print(const char* name, const std::vector<u32>& code) {
    unsigned long long hash{1469598103934665603ULL};
    for (const u32 word : code) {
        hash = (hash ^ word) * 1099511628211ULL;
    }
    std::printf("%s %zu words %016llx\n", name, code.size(), hash);
}

static std::vector<u32> Emit(Shader::Stage stage, const Shader::RuntimeInfo& runtime_info, auto&& body) {
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    IR::Program program;
    program.stage = stage;
    ir.Prologue();
    body(ir, program);
    ir.Epilogue();
    program.blocks = {&block};
    program.post_order_blocks = {&block};
    program.syntax_list.push_back({{.block = &block}, IR::AbstractSyntaxNode::Type::Block});
    program.syntax_list.push_back({{}, IR::AbstractSyntaxNode::Type::Return});
    Shader::Profile profile{};
    profile.supported_spirv = 0x00010600;
    Shader::Backend::Bindings bindings;
    return Shader::Backend::SPIRV::EmitSPIRV(profile, runtime_info, program, bindings);
}

int main() {
    const auto store_position = [](IR::IREmitter& ir, IR::Program& program) {
        for (u32 element = 0; element < 4; ++element) {
            const auto attribute{static_cast<IR::Attribute>(static_cast<u32>(IR::Attribute::PositionX) + element)};
            ir.SetAttribute(attribute, ir.Imm32(0.5f), ir.Imm32(0));
            program.info.stores.Set(attribute, true);
        }
        ir.SetAttribute(IR::Attribute::Generic0X, ir.Imm32(1.0f), ir.Imm32(0));
        program.info.stores.Set(IR::Attribute::Generic0X, true);
    };
    Print("vertex", Emit(Shader::Stage::VertexB, {}, store_position));
    Shader::RuntimeInfo geometry_info{};
    geometry_info.input_topology = Shader::InputTopology::Triangles;
    Print("geometry", Emit(Shader::Stage::Geometry, geometry_info, [&](IR::IREmitter& ir, IR::Program& program) {
              program.output_topology = Shader::OutputTopology::TriangleStrip;
              program.output_vertices = 3;
              program.invocations = 1;
              store_position(ir, program);
              ir.EmitVertex(ir.Imm32(0));
          }));
    Shader::RuntimeInfo fragment_info{};
    fragment_info.previous_stage_stores.Set(IR::Attribute::Generic0X, true);
    fragment_info.generic_input_types[0] = Shader::AttributeType::Float;
    Print("fragment", Emit(Shader::Stage::Fragment, fragment_info, [](IR::IREmitter& ir, IR::Program& program) {
              ir.SetFragColor(0, 0, ir.GetAttribute(IR::Attribute::Generic0X));
              program.info.loads.Set(IR::Attribute::Generic0X, true);
              program.info.stores_frag_color[0] = true;
          }));
}

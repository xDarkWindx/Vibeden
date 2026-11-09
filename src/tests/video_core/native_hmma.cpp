// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include <filesystem>
#include <fstream>
#include <iostream>
#include <catch2/catch_test_macros.hpp>
#include "shader_recompiler/backend/spirv/spirv_emit_context.h"
#include "shader_recompiler/backend/spirv/emit_spirv_instructions.h"
#include "shader_recompiler/frontend/ir/ir_emitter.h"
#include "hmma_spirv_interpreter.h"
namespace IR=Shader::IR;
namespace SPV=Shader::Backend::SPIRV;

TEST_CASE("Compact HMMA executes the emitted SPIRV with CPU dense rounding bits for both shapes", "[native-shader][native-hmma]") {
    for(u32 depth:{8U,16U}) for(bool zero_c:{false,true}) for(u32 seed:{0U,17U,91U,100U,101U,102U,103U,104U}) {
        Shader::Profile profile{};profile.supported_spirv=0x10300;profile.max_subgroup_size=32;
        Shader::RuntimeInfo runtime{};
        Shader::ObjectPool<IR::Inst> pool;IR::Block block{pool};IR::IREmitter ir{block};
        auto a=ir.CompositeConstruct(ir.Imm32(0),ir.Imm32(0),ir.Imm32(0),ir.Imm32(0));
        auto b=ir.CompositeConstruct(ir.Imm32(0),ir.Imm32(0));
        auto tensor=ir.TensorMulAdd(a,b,b,depth);
        (void)ir.TensorMulAdd(a,b,b,depth==8?16:8); // both shapes share the same function in one program
        IR::Program program{};program.stage=Shader::Stage::Compute;program.workgroup_size={32,1,1};
        program.blocks={&block};program.info.uses_subgroup_invocation_id=true;program.info.uses_subgroup_shuffles=true;
        Shader::Backend::Bindings bindings;SPV::EmitContext ctx{profile,runtime,program,bindings};
        ctx.SetMemoryModel(spv::AddressingModel::Logical,spv::MemoryModel::GLSL450);
        SPV::DefineSoftwareMatrixFunctions(ctx,program);
        const auto entry=ctx.OpFunction(ctx.void_id,spv::FunctionControlMask::MaskNone,ctx.TypeFunction(ctx.void_id));ctx.AddLabel();
        const auto za=ctx.ConstantComposite(ctx.U32[4],ctx.Const(0U),ctx.Const(0U),ctx.Const(0U),ctx.Const(0U));
        const auto z=ctx.ConstantComposite(ctx.U32[2],ctx.Const(0U),ctx.Const(0U));
        SPV::EmitTensorMulAdd(ctx,tensor.Inst(),za,z,z);
        ctx.OpReturn();ctx.OpFunctionEnd();
        ctx.AddCapability(spv::Capability::Shader);
        ctx.AddEntryPoint(spv::ExecutionModel::GLCompute,entry,"main",ctx.interfaces);
        ctx.AddExecutionMode(entry,spv::ExecutionMode::LocalSize,32,1,1);
        const auto binary=ctx.Assemble();
        std::array<std::array<float,16>,16> A{};
        std::array<std::array<float,8>,16> B{},C{};
        for(u32 r=0;r<16;++r) for(u32 k=0;k<16;++k) A[r][k]=HmmaTest::Decode(HmmaTest::Encode((int((r*17+k*5+seed)%199)-99)*0.00731f));
        for(u32 k=0;k<16;++k) for(u32 c=0;c<8;++c) {
            B[k][c]=HmmaTest::Decode(HmmaTest::Encode((int((k*7+c*3+seed)%211)-105)*0.00917f));
            C[k][c]=zero_c?0.f:HmmaTest::Decode(HmmaTest::Encode((int((k*5+c*3+seed)%97)-48)*0.00319f));
        }
        if(seed>=100) {
            for(u32 r=0;r<16;++r) for(u32 k=0;k<16;++k) {
                A[r][k]=seed==100?HmmaTest::Decode(u16(1+(r+k)%7)):
                    seed==101?(k==0?INFINITY:0.f):
                    seed==102?(k==0?HmmaTest::Decode(u16((r&1)?0xfe55:0x7e01)):0.f):
                    seed==103?65504.f:(k==0?65504.f:k==1?1.f:k==2?-65504.f:k==3?1.f:0.f);
            }
            for(u32 k=0;k<16;++k) for(u32 col=0;col<8;++col) {
                B[k][col]=seed==104?((k==0||k==2)?65504.f:(k==1||k==3)?1.f:0.f):seed==103?2.f:1.f;
                C[k][col]=0.f;
            }
        }
        auto pack=[](float x,float y){return HmmaTest::Encode(x)|(u32{HmmaTest::Encode(y)}<<16);};
        HmmaTest::Fragments inputs{};
        for(u32 l=0;l<32;++l) {
            const u32 row=l/4,col=l%4;
            for(u32 i=0;i<4;++i) inputs[l][i]=pack(A[row+(i%2)*8][col*2+(i/2)*8],A[row+(i%2)*8][col*2+(i/2)*8+1]);
            for(u32 i=0;i<2;++i) {
                inputs[l][4+i]=pack(B[col*2+i*8][row],B[col*2+i*8+1][row]);
                inputs[l][6+i]=pack(C[row+i*8][col*2],C[row+i*8][col*2+1]);
            }
        }
        const auto result=HmmaTest::Execute(binary,ctx.software_matrix_function.value,ctx.subgroup_local_invocation_id.value,inputs,depth);
        // Independent dense row/column reference, no shuffle/lane arithmetic in the product itself.
        std::array<std::array<float,8>,16> expected{};
        for(u32 r=0;r<16;++r) for(u32 c=0;c<8;++c) {
            float sum=C[r][c];
            for(u32 k=0;k<depth;++k) {sum=std::fma(A[r][k],B[k][c],sum);if(k%8==7)sum=HmmaTest::Decode(HmmaTest::Encode(sum));}
            expected[r][c]=sum;
        }
        for(u32 l=0;l<32;++l) for(u32 i=0;i<2;++i) {
            INFO("depth="<<depth<<" zero C="<<zero_c<<" seed="<<seed<<" lane="<<l<<" word="<<i);
            REQUIRE(result[l][i]==pack(expected[l/4+i*8][(l%4)*2],expected[l/4+i*8][(l%4)*2+1]));
        }
        if(const char* path=std::getenv("NATIVE_HMMA_SPIRV_OUT")) {
            std::filesystem::create_directories(path);
            std::ofstream f{std::filesystem::path(path)/("hmma-"+std::to_string(depth)+".spv"),std::ios::binary};
            f.write(reinterpret_cast<const char*>(binary.data()),binary.size()*4);REQUIRE(f.good());
        }
    }
}

TEST_CASE("Compact HMMA refuses subgroup profiles that cannot represent a guest warp", "[native-shader][native-hmma]") {
    for(u32 mode=0;mode<6;++mode) {
        Shader::ObjectPool<IR::Inst> pool;IR::Block block{pool};IR::IREmitter ir{block};
        auto a=ir.CompositeConstruct(ir.Imm32(0),ir.Imm32(0),ir.Imm32(0),ir.Imm32(0));
        auto b=ir.CompositeConstruct(ir.Imm32(0),ir.Imm32(0));(void)ir.TensorMulAdd(a,b,b,16);
        IR::Program p{};p.stage=Shader::Stage::Compute;p.blocks={&block};p.workgroup_size={32,1,1};
        p.info.uses_subgroup_invocation_id=true;p.info.uses_subgroup_shuffles=true;
        Shader::Profile profile{};profile.supported_spirv=mode==0?0x10000:0x10300;
        profile.max_subgroup_size=mode==1?16:mode==4?64:32;
        profile.warp_size_potentially_larger_than_guest=mode==5;
        if(mode==2) profile.supported_subgroup_stages=0;
        if(mode==3) profile.has_broken_spirv_subgroup_shuffle=true;
        Shader::RuntimeInfo runtime{};Shader::Backend::Bindings bindings;SPV::EmitContext ctx{profile,runtime,p,bindings};
        bool refused=false;
        try {SPV::DefineSoftwareMatrixFunctions(ctx,p);} catch(const Shader::NotImplementedException&) {refused=true;}
        REQUIRE(refused);
    }
}

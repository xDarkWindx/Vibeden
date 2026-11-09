// SPDX-License-Identifier: GPL-3.0-or-later
// Reuse the real Maxwell test environment/interpreter and native visitor dispatch, not a second lowering.
#include "../../src/tests/video_core/native_shader.cpp"
#include <iostream>
TEST_CASE("Compact HMMA keeps many native operations in a shared SPIRV function", "[native-hmma-size]") {
    constexpr u32 count=372;
    std::array<size_t,2> sizes{};
    for(bool compact:{false,true}) {
        Shader::ObjectPool<IR::Inst> pool;IR::Block block{pool};IR::IREmitter ir{block};
        const auto lane=ir.LaneId();
        for(u32 r=8;r<34;++r) ir.SetReg(static_cast<IR::Reg>(r),ir.IAdd(ir.Imm32(0x3c003800U+r),lane));
        std::vector<Native> source;
        for(u32 i=0;i<count;++i) source.push_back({{0x0820023cU|(compact?0x7000U:0U),16,0x800U|32U,0}});
        source.push_back(VertexTransform.back());
        // P0 true is the retained expansion; its arithmetic is the pre-S11 inline path.
        TranslateScalarNative(source,block);
        const auto offset=ir.IMul(lane,ir.Imm32(8));
        ir.WriteShared(32,offset,ir.GetReg(IR::Reg::R32));
        ir.WriteShared(32,ir.IAdd(offset,ir.Imm32(4)),ir.GetReg(IR::Reg::R33));
        IR::Program p{};p.stage=Shader::Stage::Compute;p.workgroup_size={32,1,1};p.shared_memory_size=256;
        p.blocks={&block};p.post_order_blocks={&block};
        p.syntax_list.push_back({{.block=&block},IR::AbstractSyntaxNode::Type::Block});
        p.syntax_list.push_back({{},IR::AbstractSyntaxNode::Type::Return});
        Shader::Optimization::SsaRewritePass(p);
        Shader::Optimization::IdentityRemovalPass(p);
        Shader::Optimization::DeadCodeEliminationPass(p);
        EmptyEnvironment env;Shader::Optimization::CollectShaderInfoPass(env,p);
        Shader::Profile profile{};profile.supported_spirv=0x10500;profile.max_subgroup_size=32;
        profile.support_int16=true;profile.support_vote=true;profile.support_shuffle_relative=true;
        const auto binary=Shader::Backend::SPIRV::EmitSPIRV(profile,p);
        sizes[compact]=binary.size()*4;
        u32 functions=0,calls=0,loops=0;
        for(size_t at=5;at<binary.size();) {
            const u32 words=binary[at]>>16;REQUIRE(words!=0);
            const auto op=spv::Op(binary[at]&65535);
            functions+=op==spv::Op::OpFunction;calls+=op==spv::Op::OpFunctionCall;loops+=op==spv::Op::OpLoopMerge;
            at+=words;
        }
        std::cout<<"HMMA-size count="<<count<<" compact="<<compact<<" bytes="<<sizes[compact]
                 <<" functions="<<functions<<" calls="<<calls<<" loops="<<loops<<'\n';
        if(compact) {REQUIRE(functions==2);REQUIRE(calls==count);REQUIRE(loops==1);}
        else {REQUIRE(functions==1);REQUIRE(calls==0);}
        if(const char* path=std::getenv("NATIVE_HMMA_SPIRV_OUT")) {
            std::filesystem::create_directories(path);
            std::ofstream file{std::filesystem::path(path)/(compact?"many-compact.spv":"many-inline.spv"),std::ios::binary};
            file.write(reinterpret_cast<const char*>(binary.data()),binary.size()*4);REQUIRE(file.good());
        }
    }
    REQUIRE(sizes[1]<sizes[0]/10);
}

TEST_CASE("Captured c2f00 and dda00 HMMA projections measure actual fragment streams", "[native-hmma-size]") {
    const char* directory=std::getenv("NATIVE_HMMA_DUMP_DIR");
    if(!directory) SKIP("Set NATIVE_HMMA_DUMP_DIR to the uploaded raw native dump; these are HMMA projections, not whole shaders");
    for(const std::string base:{"296cac2f00","296cadda00"}) {
        std::filesystem::path path;
        for(const auto& entry:std::filesystem::directory_iterator(directory))
            if(entry.path().filename().string().find("_native_"+base+"_rejected_at_")!=std::string::npos) path=entry.path();
        REQUIRE_FALSE(path.empty());
        std::ifstream file{path,std::ios::binary|std::ios::ate};REQUIRE(file.good());
        const auto bytes=static_cast<size_t>(file.tellg());REQUIRE(bytes%sizeof(Native)==0);
        std::vector<Native> raw(bytes/sizeof(Native));file.seekg(0);file.read(reinterpret_cast<char*>(raw.data()),bytes);REQUIRE(file.good());
        std::vector<Native> words;
        for(const auto& w:raw) if(w.Bits(0,12)==0x23c) {REQUIRE(w.Bits(12,4)==7);words.push_back(w);}
        REQUIRE_FALSE(words.empty());
        std::array<size_t,2> sizes{};
        for(bool compact:{false,true}) {
            Shader::ObjectPool<IR::Inst> pool;IR::Block block{pool};IR::IREmitter ir{block};const auto lane=ir.LaneId();
            for(u32 r=0;r<240;++r) ir.SetReg(static_cast<IR::Reg>(r),ir.IAdd(ir.Imm32(0x3c003800U+r),lane));
            for(u32 i=0;i<words.size();++i) {
                auto word=words[i];if(!compact)word.words[0]&=~0x7000U;
                const std::array<Native,2> source{{word,VertexTransform.back()}};TranslateScalarNative(source,block);
                // Keep EVERY captured HMMA alive without assuming the absent original cbuf/QMD/memory context.
                // The stores are test sinks; this measures the real HMMA stream, never the full captured shader.
                const auto offset=ir.IAdd(ir.IMul(lane,ir.Imm32(8)),ir.Imm32(i*256));
                const auto d=static_cast<IR::Reg>(word.Bits(16,8));
                ir.WriteShared(32,offset,ir.GetReg(d));ir.WriteShared(32,ir.IAdd(offset,ir.Imm32(4)),ir.GetReg(d+1));
            }
            IR::Program p{};p.stage=Shader::Stage::Compute;p.workgroup_size={32,1,1};p.shared_memory_size=words.size()*256;
            p.blocks={&block};p.post_order_blocks={&block};
            p.syntax_list.push_back({{.block=&block},IR::AbstractSyntaxNode::Type::Block});p.syntax_list.push_back({{},IR::AbstractSyntaxNode::Type::Return});
            EmptyEnvironment env;
            Shader::Optimization::SsaRewritePass(p);Shader::Optimization::ConstantPropagationPass(env,p);
            Shader::Optimization::IdentityRemovalPass(p);Shader::Optimization::DeadCodeEliminationPass(p);
            Shader::Optimization::CollectShaderInfoPass(env,p);
            Shader::Profile profile{};profile.supported_spirv=0x10500;profile.max_subgroup_size=32;profile.support_int16=true;profile.support_vote=true;profile.support_shuffle_relative=true;
            const auto binary=Shader::Backend::SPIRV::EmitSPIRV(profile,p);sizes[compact]=binary.size()*4;
            u32 calls=0;for(size_t at=5;at<binary.size();) {const u32 n=binary[at]>>16;REQUIRE(n!=0);calls+=spv::Op(binary[at]&65535)==spv::Op::OpFunctionCall;at+=n;}
            REQUIRE(calls==(compact?words.size():0));
            std::cout<<"HMMA-projection "<<base<<" count="<<words.size()<<" compact="<<compact<<" bytes="<<sizes[compact]<<" calls="<<calls<<'\n';
            if(const char* out=std::getenv("NATIVE_HMMA_SPIRV_OUT")) {std::ofstream f{std::filesystem::path(out)/(base+(compact?"-compact.spv":"-inline.spv")),std::ios::binary};f.write(reinterpret_cast<const char*>(binary.data()),binary.size()*4);REQUIRE(f.good());}
        }
        REQUIRE(sizes[1]<sizes[0]/10);
    }
}

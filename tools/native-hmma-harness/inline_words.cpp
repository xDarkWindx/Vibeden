// SPDX-License-Identifier: GPL-3.0-or-later
// Compare normalized Maxwell words against the pre-S11 header: the retained guarded expansion must be identical.
#include <array>
#include <iostream>
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"
int main(int argc,char**) {
    using Shader::Ampere::Instruction;
    for(u32 depth:{8U,16U}) for(u32 c:{24U,255U}) {
        const u32 pred=argc>1?0U:7U;
        const std::array<Instruction,2> input{{{{0x0820023cU|(pred<<12),16,(depth==16?0x800U:0U)|c,0}},{{0x794d,0,0x03800000,0}}}};
        const auto result=Shader::Ampere::LowerToMaxwell(input);
        if(!result) return 2;
        std::cout<<std::hex<<depth<<' '<<c<<' '<<result.instructions.size()<<'\n';
        for(u64 word:result.instructions)std::cout<<(word|0x70000ULL)<<'\n';
    }
}

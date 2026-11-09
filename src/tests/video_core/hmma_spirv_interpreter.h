// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Test-only interpreter of the ACTUAL software HMMA function emitted by Sirit. No HMMA algorithm is implemented here:
// it executes its scalar/vector instructions, uniform control flow and 32-lane shuffle. Unsupported ops fail closed.
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <string>
#include "common/common_types.h"
#include <stdexcept>
#include <unordered_map>
#include <vector>
#include <spirv/unified1/spirv.hpp11>
#include <spirv/unified1/GLSL.std.450.h>
namespace HmmaTest {
inline float Decode(u16 h) {
    const u32 e=(h>>10)&31,m=h&1023;
    const float f=e==31 ? (m? std::numeric_limits<float>::quiet_NaN():INFINITY):
        e==0? std::ldexp(float(m),-24):std::ldexp(float(1024+m),int(e)-25);
    return (h&0x8000)?-f:f;
}
inline u16 Encode(float f) {
    const u16 sign=std::signbit(f)?0x8000:0;
    f=std::abs(f);
    if (std::isnan(f)) return 0xfe01; // Same explicit test NaN encoding as EncodeTestHalf in the existing CPU reference.
    if (f>=65520) return sign|0x7c00;
    if (f<0x1p-14f) return sign|u16(std::nearbyint(std::ldexp(double(f),24)));
    int e; std::frexp(f,&e);--e;
    u32 m=u32(std::nearbyint((std::ldexp(double(f),-e)-1)*1024));
    if (m==1024) {m=0;++e;}
    return sign|u16((e+15)<<10)|u16(m);
}
using Value=std::vector<u32>;
using Warp=std::array<Value,32>;
using Fragments=std::array<std::array<u32,8>,32>; // A0..3, B0..1, C0..1
inline std::array<std::array<u32,2>,32> Execute(const std::vector<u32>& binary,u32 function,u32 lane_variable,
                                               const Fragments& input,u32 depth) {
    struct Op { spv::Op code; std::vector<u32> x; };
    std::vector<Op> code;
    std::unordered_map<u32,Warp> v,mem;
    std::unordered_map<u32,size_t> labels;
    bool in_function=false;
    size_t parameter=0;
    for (size_t at=5;at<binary.size();) {
        const u32 n=binary.at(at)>>16;
        if (!n || at+n>binary.size()) throw std::runtime_error("Malformed SPIR-V");
        Op op{spv::Op(binary[at]&65535),{binary.begin()+at+1,binary.begin()+at+n}};
        if (op.code==spv::Op::OpConstant) for (auto& lane:v[op.x.at(1)]) lane={op.x.at(2)};
        if (op.code==spv::Op::OpFunction) in_function=op.x.at(1)==function;
        if (in_function) {
            if (op.code==spv::Op::OpFunctionParameter) {
                for (u32 lane=0;lane<32;++lane) {
                    const size_t begin=parameter==0?0:parameter==1?4:6, count=parameter==0?4:2;
                    if (parameter==3) v[op.x.at(1)][lane]={depth};
                    else v[op.x.at(1)][lane]=Value(input[lane].begin()+begin,input[lane].begin()+begin+count);
                }
                ++parameter;
            } else if (op.code!=spv::Op::OpFunction) {
                if (op.code==spv::Op::OpLabel) labels[op.x.at(0)]=code.size();
                code.push_back(std::move(op));
            }
        }
        at+=n;
    }
    if (parameter!=4) throw std::runtime_error("Missing HMMA function or parameter");
    for (size_t pc=0,steps=0;pc<code.size();++pc) {
        if (++steps>100000) throw std::runtime_error("SPIR-V loop did not terminate");
        const auto& op=code[pc];const auto& x=op.x;
        if (op.code==spv::Op::OpReturnValue) {
            std::array<std::array<u32,2>,32> result{};
            for (u32 l=0;l<32;++l) for (u32 i=0;i<2;++i) result[l][i]=v.at(x[0])[l].at(i);
            return result;
        }
        if (op.code==spv::Op::OpBranch) { pc=labels.at(x[0]);continue; }
        if (op.code==spv::Op::OpBranchConditional) {
            const bool take=v.at(x[0])[0].at(0)!=0;
            for (const auto& lane:v.at(x[0])) if ((lane.at(0)!=0)!=take) throw std::runtime_error("Nonuniform test branch");
            pc=labels.at(x[take?1:2]);continue;
        }
        if (op.code==spv::Op::OpStore) {mem[x[0]]=v.at(x[1]);continue;}
        if (op.code==spv::Op::OpLabel || op.code==spv::Op::OpLoopMerge || op.code==spv::Op::OpSelectionMerge) continue;
        if (op.code==spv::Op::OpVariable) {for(auto& lane:mem[x.at(1)])lane={0};continue;}
        Warp out;
        for(u32 l=0;l<32;++l) {
            auto scalar=[&](size_t at){return v.at(x.at(at))[l].at(0);};
            auto fp=[&](size_t at){return std::bit_cast<float>(scalar(at));};
            u32 a=0;
            switch(op.code) {
            case spv::Op::OpLoad:
                out[l]=x.at(2)==lane_variable?Value{l}:mem.at(x.at(2))[l];continue;
            case spv::Op::OpCompositeExtract: out[l]={v.at(x.at(2))[l].at(x.at(3))};continue;
            case spv::Op::OpCompositeConstruct:
                for(size_t i=2;i<x.size();++i) for(u32 c:v.at(x[i])[l])out[l].push_back(c);
                continue;
            case spv::Op::OpGroupNonUniformShuffle: out[l]=v.at(x.at(3)).at(scalar(4));continue;
            case spv::Op::OpBitcast: out[l]=v.at(x.at(2))[l];continue;
            case spv::Op::OpSelect: out[l]=v.at(x.at(scalar(2)?3:4))[l];continue;
            case spv::Op::OpIAdd:a=scalar(2)+scalar(3);break;
            case spv::Op::OpBitwiseAnd:a=scalar(2)&scalar(3);break;
            case spv::Op::OpBitwiseOr:a=scalar(2)|scalar(3);break;
            case spv::Op::OpShiftRightLogical:a=scalar(2)>>scalar(3);break;
            case spv::Op::OpShiftLeftLogical:a=scalar(2)<<scalar(3);break;
            case spv::Op::OpUGreaterThanEqual:a=scalar(2)>=scalar(3);break;
            case spv::Op::OpULessThan:a=scalar(2)<scalar(3);break;
            case spv::Op::OpIEqual:a=scalar(2)==scalar(3);break;
            case spv::Op::OpFMul:a=std::bit_cast<u32>(fp(2)*fp(3));break;
            case spv::Op::OpExtInst:
                switch(x.at(3)) {
                case GLSLstd450UnpackHalf2x16:{const u32 packed=scalar(4);out[l]={std::bit_cast<u32>(Decode(u16(packed))),std::bit_cast<u32>(Decode(u16(packed>>16)))};continue;}
                case GLSLstd450PackHalf2x16:{auto value=v.at(x.at(4))[l];a=Encode(std::bit_cast<float>(value.at(0)))|(u32{Encode(std::bit_cast<float>(value.at(1)))}<<16);break;}
                case GLSLstd450RoundEven:a=std::bit_cast<u32>(std::nearbyint(fp(4)));break;
                case GLSLstd450Fma:a=std::bit_cast<u32>(std::fma(fp(4),fp(5),fp(6)));break;
                default:throw std::runtime_error("Unsupported SPIR-V extended instruction");
                } break;
            default:throw std::runtime_error("Unsupported software HMMA opcode "+std::to_string(u32(op.code)));
            }
            out[l]={a};
        }
        v[x.at(1)]=std::move(out);
    }
    throw std::runtime_error("Software HMMA function did not return");
}
} // namespace HmmaTest

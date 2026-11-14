// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// S7 investigation probe (docs/history/native-shader-gaps-record.md S7.1). Runs a dumped native program (S7_BIN)
// through the real lowering and frontend and executes the lowered Maxwell words with a 32-lane IR executor (one warp,
// tid 0..31).
// Cases: [s7run] the tail of c2f00 from native 0x2830 against an independent ldmatrix/mma/bias/ReLU reference
// (S7_BIN must be the c2f00 dump; S7_MUT=norelu|swapb mutates the REFERENCE, to show the check is sensitive);
// [s7gen] the tail from S7_FROM (hex byte offset), no reference, prints the stores of lane 0;
// [s7sweep] the whole program for several workgroup ids (S7_LIST=a,b,c or S7_N/S7_STEP), prints fetch coordinates and
// store addresses. Interference: loads and image fetches return synthetic values, constant buffers are
// 0x1000*bank+offset, only warp 0 runs, barriers and shared memory between warps are not modelled, and HMMA inputs are
// small exact halves (so rounding order is NOT exercised). Not a test: it is not part of tests.exe.
#include "tests/video_core/native_shader.cpp"
#include <map>
#include <cstdio>
namespace {
struct Val { std::array<u64, 32> s{}; std::array<std::array<u32, 4>, 32> v{}; };
struct WarpState {
    std::array<std::array<u32, IR::NUM_REGS>, 32> regs{};
    std::array<std::array<bool, 7>, 32> preds{};
    std::array<std::array<bool, 4>, 32> flags{}; // Z S C O
    std::map<u32, u32> shared_written;
    std::map<std::pair<u32, u64>, u32> global_written; // (lane, address) -> word
    std::function<u32(u32)> shared_default;
    std::function<u32(u32, u32)> cbuf;
    std::function<u32(u64)> global_default;
    u32 tid_base = 0, ctaid = 0;
    std::vector<std::array<u32, 4>> fetches; // lane, x, y, handle
};
float F(u64 x) { return std::bit_cast<float>(static_cast<u32>(x)); }
u64 B(float x) { return std::bit_cast<u32>(x); }
void Run(IR::Block& block, WarpState& st) {
    std::unordered_map<const IR::Inst*, Val> values;
    const auto arg = [&](const IR::Value& value, u32 lane) -> u64 {
        if (!value.IsImmediate()) return values.at(value.Inst()).s[lane];
        switch (value.Type()) {
        case IR::Type::U1: return value.U1();
        case IR::Type::U32: return value.U32();
        case IR::Type::F32: return B(value.F32());
        case IR::Type::U16: return value.U16();
        case IR::Type::F16: return value.U16();
        case IR::Type::U64: return value.U64();
        default: FAIL("immediate type " << static_cast<int>(value.Type()));
        }
        return 0;
    };
    const auto vec = [&](const IR::Value& value, u32 lane) -> std::array<u32, 4> { return values.at(value.Inst()).v[lane]; };
    for (const auto& inst : block.Instructions()) {
        Val out;
        const auto op = inst.GetOpcode();
        if (op == IR::Opcode::VoteAny || op == IR::Opcode::VoteAll || op == IR::Opcode::VoteEqual || op == IR::Opcode::SubgroupBallot) {
            u32 mask = 0;
            for (u32 l = 0; l < 32; ++l) if (arg(inst.Arg(0), l)) mask |= 1u << l;
            for (u32 l = 0; l < 32; ++l) out.s[l] = op == IR::Opcode::SubgroupBallot ? mask : op == IR::Opcode::VoteAny ? mask != 0 : op == IR::Opcode::VoteAll ? mask == 0xffffffffu : (mask == 0 || mask == 0xffffffffu);
            values.emplace(&inst, out);
            continue;
        }
        for (u32 lane = 0; lane < 32; ++lane) {
            const auto A = [&](size_t i) { return arg(inst.Arg(i), lane); };
            u64 r = 0;
            switch (op) {
            case IR::Opcode::GetRegister: r = static_cast<u32>(inst.Arg(0).Reg()) == 255 ? 0 : st.regs[lane][static_cast<u32>(inst.Arg(0).Reg())]; break;
            case IR::Opcode::SetRegister: if (static_cast<u32>(inst.Arg(0).Reg()) != 255) st.regs[lane][static_cast<u32>(inst.Arg(0).Reg())] = static_cast<u32>(A(1)); break;
            case IR::Opcode::GetPred: r = st.preds[lane][static_cast<u32>(inst.Arg(0).Pred())]; break;
            case IR::Opcode::SetPred: st.preds[lane][static_cast<u32>(inst.Arg(0).Pred())] = A(1) != 0; break;
            case IR::Opcode::GetZFlag: r = st.flags[lane][0]; break; case IR::Opcode::GetSFlag: r = st.flags[lane][1]; break;
            case IR::Opcode::GetCFlag: r = st.flags[lane][2]; break; case IR::Opcode::GetOFlag: r = st.flags[lane][3]; break;
            case IR::Opcode::SetZFlag: st.flags[lane][0] = A(0); break; case IR::Opcode::SetSFlag: st.flags[lane][1] = A(0); break;
            case IR::Opcode::SetCFlag: st.flags[lane][2] = A(0); break; case IR::Opcode::SetOFlag: st.flags[lane][3] = A(0); break;
            case IR::Opcode::BitCastF32U32: case IR::Opcode::BitCastU32F32: case IR::Opcode::PackFloat2x16: case IR::Opcode::UnpackFloat2x16: r = A(0); break;
            case IR::Opcode::BitFieldUExtract: { const u32 o = A(1), c = A(2); r = c >= 32 ? A(0) : (static_cast<u32>(A(0)) >> o) & ((1u << c) - 1); break; }
            case IR::Opcode::BitFieldSExtract: { const u32 o = A(1), c = A(2); const u32 x = static_cast<u32>(A(0)) >> o; r = c >= 32 ? x : static_cast<u32>(static_cast<s32>(x << (32 - c)) >> (32 - c)); break; }
            case IR::Opcode::BitwiseAnd32: r = A(0) & A(1); break; case IR::Opcode::BitwiseOr32: r = A(0) | A(1); break;
            case IR::Opcode::BitwiseXor32: r = A(0) ^ A(1); break; case IR::Opcode::BitwiseNot32: r = static_cast<u32>(~A(0)); break;
            case IR::Opcode::CompositeConstructF16x2: r = (A(0) & 0xffff) | ((A(1) & 0xffff) << 16); break;
            case IR::Opcode::CompositeExtractF16x2: r = (A(0) >> (16 * A(1))) & 0xffff; break;
            case IR::Opcode::CompositeConstructU32x2: case IR::Opcode::CompositeConstructU32x3: case IR::Opcode::CompositeConstructU32x4:
                for (size_t i = 0; i < inst.NumArgs(); ++i) out.v[lane][i] = static_cast<u32>(A(i)); break;
            case IR::Opcode::CompositeExtractU32x2: case IR::Opcode::CompositeExtractU32x3: case IR::Opcode::CompositeExtractU32x4:
                r = vec(inst.Arg(0), lane)[static_cast<u32>(A(1))]; break;
            case IR::Opcode::PackUint2x32: r = static_cast<u32>(vec(inst.Arg(0), lane)[0]) | (u64{vec(inst.Arg(0), lane)[1]} << 32); break;
            case IR::Opcode::ConvertF16F32: r = EncodeTestHalf(F(A(0))); break;
            case IR::Opcode::ConvertF32F16: r = B(static_cast<float>(DecodeTestHalf(static_cast<u16>(A(0))))); break;
            case IR::Opcode::ConvertF32U32: r = B(static_cast<float>(static_cast<u32>(A(0)))); break;
            case IR::Opcode::ConvertU32F32: r = static_cast<u32>(F(A(0))); break;
            case IR::Opcode::FPFma32: r = B(std::fma(F(A(0)), F(A(1)), F(A(2)))); break;
            case IR::Opcode::FPFma16: r = EncodeTestHalf(std::fma(DecodeTestHalf(static_cast<u16>(A(0))), DecodeTestHalf(static_cast<u16>(A(1))), DecodeTestHalf(static_cast<u16>(A(2))))); break;
            case IR::Opcode::FPMul32: r = B(F(A(0)) * F(A(1))); break;
            case IR::Opcode::FPMax32: r = B(std::fmax(F(A(0)), F(A(1)))); break; case IR::Opcode::FPMin32: r = B(std::fmin(F(A(0)), F(A(1)))); break;
            case IR::Opcode::FPClamp32: r = B(std::clamp(F(A(0)), F(A(1)), F(A(2)))); break;
            case IR::Opcode::FPIsNan32: r = std::isnan(F(A(0))); break; case IR::Opcode::FPTrunc32: r = B(std::trunc(F(A(0)))); break;
            case IR::Opcode::FPOrdGreaterThanEqual32: r = F(A(0)) >= F(A(1)); break;
            case IR::Opcode::FindUMsb32: r = A(0) ? 31u - std::countl_zero(static_cast<u32>(A(0))) : ~0u; break;
            case IR::Opcode::IAdd32: r = static_cast<u32>(A(0) + A(1)); break; case IR::Opcode::ISub32: r = static_cast<u32>(A(0) - A(1)); break;
            case IR::Opcode::IAdd64: r = A(0) + A(1); break; case IR::Opcode::IMul32: r = static_cast<u32>(A(0) * A(1)); break;
            case IR::Opcode::INeg32: r = static_cast<u32>(0u - A(0)); break;
            case IR::Opcode::IAbs32: r = static_cast<s32>(A(0)) < 0 ? 0u - static_cast<u32>(A(0)) : static_cast<u32>(A(0)); break;
            case IR::Opcode::INotEqual: r = static_cast<u32>(A(0)) != static_cast<u32>(A(1)); break;
            case IR::Opcode::ULessThan: r = static_cast<u32>(A(0)) < static_cast<u32>(A(1)); break;
            case IR::Opcode::UGreaterThan: r = static_cast<u32>(A(0)) > static_cast<u32>(A(1)); break;
            case IR::Opcode::UGreaterThanEqual: r = static_cast<u32>(A(0)) >= static_cast<u32>(A(1)); break;
            case IR::Opcode::SLessThan: r = static_cast<s32>(A(0)) < static_cast<s32>(A(1)); break;
            case IR::Opcode::SLessThanEqual: r = static_cast<s32>(A(0)) <= static_cast<s32>(A(1)); break;
            case IR::Opcode::SGreaterThan: r = static_cast<s32>(A(0)) > static_cast<s32>(A(1)); break;
            case IR::Opcode::SGreaterThanEqual: r = static_cast<s32>(A(0)) >= static_cast<s32>(A(1)); break;
            case IR::Opcode::UMax32: r = std::max<u32>(A(0), A(1)); break;
            case IR::Opcode::LogicalAnd: r = A(0) && A(1); break; case IR::Opcode::LogicalNot: r = !A(0); break;
            case IR::Opcode::SelectU32: case IR::Opcode::SelectU1: case IR::Opcode::SelectF32: r = A(0) ? A(1) : A(2); break;
            case IR::Opcode::ShiftLeftLogical32: r = A(1) < 32 ? static_cast<u32>(A(0) << A(1)) : 0; break;
            case IR::Opcode::ShiftRightLogical32: r = A(1) < 32 ? static_cast<u32>(A(0)) >> A(1) : 0; break;
            case IR::Opcode::ShiftRightArithmetic32: r = A(1) < 32 ? static_cast<u32>(static_cast<s32>(A(0)) >> A(1)) : static_cast<u32>(static_cast<s32>(A(0)) >> 31); break;
            case IR::Opcode::LaneId: r = lane; break;
            case IR::Opcode::LocalInvocationId: out.v[lane] = {st.tid_base + lane, 0, 0, 0}; break;
            case IR::Opcode::WorkgroupId: out.v[lane] = {st.ctaid, 0, 0, 0}; break;
            case IR::Opcode::Barrier: case IR::Opcode::WorkgroupMemoryBarrier: case IR::Opcode::DeviceMemoryBarrier: break;
            case IR::Opcode::CompositeExtractF32x4: r = vec(inst.Arg(0), lane)[static_cast<u32>(A(1))]; break;
            case IR::Opcode::BoundImageFetch: {
                std::array<u32, 2> xy{};
                if (!inst.Arg(1).IsImmediate() && values.at(inst.Arg(1).Inst()).v[lane][1] != 0xdeadbeef && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::CompositeConstructU32x2) { xy = {values.at(inst.Arg(1).Inst()).v[lane][0], values.at(inst.Arg(1).Inst()).v[lane][1]}; }
                else xy = {static_cast<u32>(A(1)), 0};
                st.fetches.push_back({lane, xy[0], xy[1], static_cast<u32>(A(0))});
                out.v[lane] = {B(1.0f), B(0.5f), B(0.25f), B(0.125f)};
                break;
            }
            case IR::Opcode::GetCbufU32: r = st.cbuf(static_cast<u32>(A(0)), static_cast<u32>(A(1))); break;
            case IR::Opcode::GetCbufU32x2: out.v[lane] = {st.cbuf(static_cast<u32>(A(0)), static_cast<u32>(A(1))), st.cbuf(static_cast<u32>(A(0)), static_cast<u32>(A(1)) + 4), 0, 0}; break;
            case IR::Opcode::LoadSharedU32: { const u32 a = A(0); auto it = st.shared_written.find(a); r = it != st.shared_written.end() ? it->second : st.shared_default(a); break; }
            case IR::Opcode::WriteSharedU128: { const u32 a = A(0); const auto vv = vec(inst.Arg(1), lane); if (lane == 0 || true) for (u32 i = 0; i < 4; ++i) st.shared_written[a + 4 * i] = vv[i]; break; }
            case IR::Opcode::WriteSharedU64: { const u32 a = A(0); const auto vv = vec(inst.Arg(1), lane); for (u32 i = 0; i < 2; ++i) st.shared_written[a + 4 * i] = vv[i]; break; }
            case IR::Opcode::WriteSharedU32: st.shared_written[static_cast<u32>(A(0))] = static_cast<u32>(A(1)); break;
            case IR::Opcode::WriteGlobal32: st.global_written[{lane, A(0)}] = static_cast<u32>(A(1)); break;
            case IR::Opcode::LoadGlobal32: r = st.global_default(A(0)); break;
            case IR::Opcode::LoadGlobal128: for (u32 i = 0; i < 4; ++i) out.v[lane][i] = st.global_default(A(0) + 4 * i); break;
            case IR::Opcode::GetZeroFromOp: case IR::Opcode::GetSignFromOp: case IR::Opcode::GetCarryFromOp: case IR::Opcode::GetOverflowFromOp: {
                const auto* p = inst.Arg(0).Inst();
                const u64 x = values.at(p).s[lane];
                if (op == IR::Opcode::GetZeroFromOp) r = static_cast<u32>(x) == 0;
                else if (op == IR::Opcode::GetSignFromOp) r = static_cast<u32>(x) >> 31;
                else if (p->GetOpcode() == IR::Opcode::IAdd32 || p->GetOpcode() == IR::Opcode::ISub32) {
                    const u64 a = arg(p->Arg(0), lane), b = arg(p->Arg(1), lane);
                    if (op == IR::Opcode::GetCarryFromOp) r = p->GetOpcode() == IR::Opcode::IAdd32 ? ((a + b) >> 32) & 1 : (static_cast<u32>(a) >= static_cast<u32>(b));
                    else { const s64 sa = static_cast<s32>(a), sb = static_cast<s32>(b), sr = p->GetOpcode() == IR::Opcode::IAdd32 ? sa + sb : sa - sb; r = sr != static_cast<s32>(sr); }
                } else r = 0;
                break;
            }
            case IR::Opcode::ShuffleIndex: {
                const u32 idx = A(1) & 31, clamp = A(2), seg = A(3);
                const u32 target = (idx & ~seg) | (lane & seg);
                const u32 bound = (lane & seg) | (clamp & ~seg);
                r = target <= bound ? values.at(inst.Arg(0).Inst()).s[target] : A(0);
                break;
            }
            case IR::Opcode::GetInBoundsFromOp: {
                const auto* sh = inst.Arg(0).Inst();
                const u32 idx = arg(sh->Arg(1), lane) & 31, clamp = arg(sh->Arg(2), lane), seg = arg(sh->Arg(3), lane);
                const u32 target = (idx & ~seg) | (lane & seg);
                r = target <= ((lane & seg) | (clamp & ~seg));
                break;
            }
            default: FAIL("IR op not modelled: " << IR::NameOf(op));
            }
            out.s[lane] = r;
        }
        values.emplace(&inst, out);
    }
}
std::vector<Native> LoadBin(const char* path) {
    std::ifstream f(path, std::ios::binary);
    std::vector<char> bytes((std::istreambuf_iterator<char>(f)), {});
    std::vector<Native> code(bytes.size() / 16);
    std::memcpy(code.data(), bytes.data(), code.size() * 16);
    return code;
}
double H(u32 bits) { return DecodeTestHalf(static_cast<u16>(bits)); }
// Small exactly-representable values so any accumulation order gives the same result.
u32 SmallHalf(u32 seed) { static const double t[] = {-1, -0.5, -0.25, 0, 0.25, 0.5, 1, 0.75}; return EncodeTestHalf(t[(seed * 2654435761u >> 7) % 8]); }
}
TEST_CASE("S7 c2f00 tail", "[s7run]") {
    const auto code = LoadBin(std::getenv("S7_BIN"));
    const auto lowered = Shader::Ampere::LowerToMaxwell(code, {}, true, false, 0);
    REQUIRE(lowered);
    WarpState st;
    st.shared_default = [](u32 a) { return SmallHalf(a) | (SmallHalf(a * 7 + 3) << 16); };
    st.cbuf = [](u32 b, u32 o) { return 0x1000u * b + o; };
    st.global_default = [](u64 a) { return static_cast<u32>(a * 3); };
    // Distinct, known inputs. Lane l: LDSM row addresses (R59/R58/R57) select rows of 8 matrices; B and bias are small halves.
    for (u32 lane = 0; lane < 32; ++lane) {
        for (u32 r = 0; r < 216; ++r) st.regs[lane][r] = 0x01010101u * (r & 0x7f) + lane;
        st.preds[lane] = {true, false, true, false, true, false, true};
        const u32 m = lane / 8, row = lane % 8;
        st.regs[lane][59] = 0x4000 + m * 0x80 + row * 16;
        st.regs[lane][58] = 0x8000 + m * 0x80 + row * 16;
        st.regs[lane][57] = 0xc000 + m * 0x80 + row * 16;
        for (u32 r = 10; r <= 45; ++r) st.regs[lane][r] = SmallHalf(r * 131 + lane) | (SmallHalf(r * 17 + lane * 5 + 1) << 16);
        st.regs[lane][5] = SmallHalf(lane + 900) | (SmallHalf(lane + 901) << 16);
        st.regs[lane][6] = SmallHalf(lane + 902) | (SmallHalf(lane + 903) << 16);
        st.regs[lane][68] = 0x100 + lane * 8; st.regs[lane][69] = 0x200 + lane * 8;
        for (u32 u = 0; u < 16; ++u) st.regs[lane][216 + u] = 0x11110000u + u * 0x101 + 0x1000 * (u >> 1);
    }
    const auto initial = st.regs;
    size_t executed = 0;
    const size_t lo_i = lowered.source_instruction_offsets[0x2830 / 16], hi_i = lowered.source_instruction_offsets[0x2ca0 / 16];
    std::printf("lowered range [%zu,%zu) of %zu\n", lo_i, hi_i, lowered.instructions.size());
    for (size_t i = lo_i; i < hi_i; ++i) {
        const u64 word = lowered.instructions[i];
        const auto opcode = Shader::Maxwell::Decode(word);
        if (opcode == Shader::Maxwell::Opcode::EXIT || opcode == Shader::Maxwell::Opcode::BRA) continue;
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        EmptyEnvironment env;
        Shader::Degradations degradations;
        Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
        switch (opcode) {
#define INST(name, cute, encode) case Shader::Maxwell::Opcode::name: visitor.name(word); break;
#include "shader_recompiler/frontend/maxwell/maxwell.inc"
#undef INST
        }
        Run(block, st);
        ++executed;
    }
    std::printf("executed %zu lowered words for native 0x2830..0x2c90\n", executed);
    // ---- Reference (independent of the lowering): ldmatrix.x4 + mma.m16n8k16 chain + bias + ReLU, per ISA fragment layouts.
    const auto shared = [&](u32 a) { auto it = st.shared_written.find(a); return it != st.shared_written.end() ? it->second : st.shared_default(a); };
    // A fragment k-step s: ldmatrix matrix j (0..3) has rows from lanes 8j..8j+7; reg j of lane l = row l/4, cols (l%4)*2..+1.
    struct Frag { std::array<std::array<u32, 4>, 32> reg{}; };
    const auto ldsm = [&](u32 base_reg, u32 imm) {
        Frag f;
        for (u32 l = 0; l < 32; ++l) for (u32 j = 0; j < 4; ++j) {
            u32 breg_val = initial[8 * j + (l / 4)][base_reg]; if (base_reg == 57) breg_val = initial[0][226] * 0x360u + breg_val; /* native 0x029b0/0x029d0: R60 = UR10, R57 = R60*0x360 + R57 */ const u32 row_addr = breg_val + imm; // address supplied by lane 8j + row
            f.reg[l][j] = shared(row_addr + (l % 4) * 4);
        }
        return f;
    };
    const std::array<std::pair<u32, u32>, 9> a_src{{{59, 0}, {59, 0x30}, {59, 0x60}, {58, 0}, {58, 0x30}, {58, 0x60}, {57, 0}, {57, 0x30}, {57, 0x60}}};
    std::array<u32, 9> b0{10, 14, 18, 22, 26, 30, 34, 38, 42}; if (std::getenv("S7_MUT") && std::string(std::getenv("S7_MUT")) == "swapb") std::swap(b0[3], b0[4]);
    // Matrix-level evaluation.
    std::array<std::array<double, 16>, 16> a{};
    const auto mma = [&](std::array<std::array<double, 8>, 16>& d, const Frag& af, u32 breg) {
        std::array<std::array<double, 16>, 16> am{};
        std::array<std::array<double, 8>, 16> bm{};
        for (u32 l = 0; l < 32; ++l) {
            const u32 g = l / 4, t = l % 4;
            for (u32 f = 0; f < 4; ++f) {
                const u32 row = g + ((f & 1) ? 8 : 0), col = t * 2 + (f >= 2 ? 8 : 0);
                am[row][col] = H(af.reg[l][f] & 0xffff); am[row][col + 1] = H(af.reg[l][f] >> 16);
            }
            for (u32 f = 0; f < 2; ++f) {
                const u32 k = t * 2 + f * 8;
                const u32 v = initial[l][breg + f];
                bm[k][g] = H(v & 0xffff); bm[k + 1][g] = H(v >> 16);
            }
        }
        for (u32 r = 0; r < 16; ++r) for (u32 c = 0; c < 8; ++c) for (u32 k = 0; k < 16; ++k) d[r][c] += am[r][k] * bm[k][c];
    };
    // LDSM sources are re-read from the *initial* shared data: the tail's STS writes (R60..63 to R70/R71) never overlap them here.
    std::array<std::array<double, 8>, 16> d0{}, d1{};
    for (u32 s = 0; s < 9; ++s) { const auto f = ldsm(a_src[s].first, a_src[s].second); mma(d0, f, b0[s]); mma(d1, f, b0[s] + 2); }
    int bad = 0, total = 0;
    const auto addr_of = [&](u32 lane, u32 which) { // which: 0 -> [UR8+R68], 1 -> [UR8+R69], 2 -> [UR10+R68], 3 -> [UR10+R69]
        (void)lane; (void)which; return 0; };
    (void)addr_of;
    // Collect stores per lane in program order (map ordered by address; recover by matching expected values).
    for (u32 lane = 0; lane < 32; ++lane) {
        const u32 g = lane / 4, t = lane % 4;
        const auto bias5 = initial[lane][5], bias6 = initial[lane][6];
        const auto expect = [&](double lo, double hi, u32 bias) {
            const bool norelu = std::getenv("S7_MUT") && std::string(std::getenv("S7_MUT")) == "norelu"; const auto relu = [norelu](double v) { return (v < 0 && !norelu) ? 0.0 : v; };
            return u32{EncodeTestHalf(relu(lo + H(bias & 0xffff)))} | (u32{EncodeTestHalf(relu(hi + H(bias >> 16)))} << 16);
        };
        const std::array<u32, 4> want{expect(d0[g][t * 2], d0[g][t * 2 + 1], bias5), expect(d0[g + 8][t * 2], d0[g + 8][t * 2 + 1], bias5),
                                      expect(d1[g][t * 2], d1[g][t * 2 + 1], bias6), expect(d1[g + 8][t * 2], d1[g + 8][t * 2 + 1], bias6)};
        std::array<u32, 4> got{};
        std::array<u64, 4> got_addr{};
        size_t n = 0;
        for (auto& [k, v] : st.global_written) if (k.first == lane && n < 4) { got[n] = v; got_addr[n] = k.second; ++n; }
        // Store order in the program: R49-derived, R0, R1, R48 -> identify by value set match instead of order.
        for (u32 w = 0; w < 4; ++w) {
            ++total;
            bool found = false;
            for (u32 q = 0; q < n; ++q) found |= got[q] == want[w];
            if (!found) { ++bad; if (bad <= 8) std::printf("lane %u output %u: want %08x, stores {%08x %08x %08x %08x}\n", lane, w, want[w], got[0], got[1], got[2], got[3]); }
        }
        if (lane < 2) std::printf("lane %u store addrs: %llx %llx %llx %llx (n=%zu)\n", lane, (unsigned long long)got_addr[0], (unsigned long long)got_addr[1], (unsigned long long)got_addr[2], (unsigned long long)got_addr[3], n);
    }
    std::printf("outputs matching reference: %d of %d\n", total - bad, total);
    REQUIRE(bad == 0);
}

TEST_CASE("S7 generic tail", "[s7gen]") {
    const char* path = std::getenv("S7_BIN");
    const u32 from = static_cast<u32>(std::strtoul(std::getenv("S7_FROM"), nullptr, 16));
    const auto code = LoadBin(path);
    const auto lowered = Shader::Ampere::LowerToMaxwell(code, {}, true, false, 0);
    REQUIRE(lowered);
    WarpState st;
    st.shared_default = [](u32 a) { return SmallHalf(a) | (SmallHalf(a * 7 + 3) << 16); };
    st.cbuf = [](u32 b, u32 o) { return 0x1000u * b + o; };
    st.global_default = [](u64 a) { return static_cast<u32>(a * 3); };
    for (u32 lane = 0; lane < 32; ++lane) {
        for (u32 r = 0; r < 216; ++r) st.regs[lane][r] = SmallHalf(r * 131 + lane) | (SmallHalf(r * 17 + lane * 5 + 1) << 16);
        for (u32 r : {57u, 58u, 59u, 94u, 95u, 96u, 97u, 113u, 114u, 115u, 116u}) st.regs[lane][r] = 0x4000 + (lane / 8) * 0x80 + (lane % 8) * 16 + r * 0x1000;
        st.preds[lane] = {true, false, true, false, true, false, true};
        for (u32 u = 0; u < 16; ++u) st.regs[lane][216 + u] = 0x11110000u + u * 0x101 + 0x1000 * (u >> 1);
    }
    size_t executed = 0, controls = 0;
    const size_t lo_i = lowered.source_instruction_offsets[from / 16];
    for (size_t i = lo_i; i < lowered.instructions.size(); ++i) {
        const u64 word = lowered.instructions[i];
        const auto opcode = Shader::Maxwell::Decode(word);
        if (opcode == Shader::Maxwell::Opcode::EXIT || opcode == Shader::Maxwell::Opcode::BRA) { ++controls; continue; }
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        EmptyEnvironment env;
        Shader::Degradations degradations;
        Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
        switch (opcode) {
#define INST(name, cute, encode) case Shader::Maxwell::Opcode::name: visitor.name(word); break;
#include "shader_recompiler/frontend/maxwell/maxwell.inc"
#undef INST
        }
        Run(block, st);
        ++executed;
    }
    std::printf("executed %zu lowered words (+%zu control) from native 0x%x; global stores: %zu; shared words written: %zu\n", executed, controls, from, st.global_written.size(), st.shared_written.size());
    std::map<u64, int> bases;
    for (auto& [k, v] : st.global_written) if (k.first == 0) std::printf("lane0 store %llx = %08x\n", (unsigned long long)k.second, v);
}

TEST_CASE("S7 sweep", "[s7sweep]") {
    const char* path = std::getenv("S7_BIN");
    const auto code = LoadBin(path);
    const auto lowered = Shader::Ampere::LowerToMaxwell(code, {}, true, false, 0);
    REQUIRE(lowered);
    const u32 count = static_cast<u32>(std::strtoul(std::getenv("S7_N"), nullptr, 10));
    const u32 step = static_cast<u32>(std::strtoul(std::getenv("S7_STEP"), nullptr, 10));
    std::vector<u32> ctas; if (const char* l = std::getenv("S7_LIST")) { for (const char* q = l; *q;) { ctas.push_back(std::strtoul(q, const_cast<char**>(&q), 10)); if (*q == ',') ++q; } } else for (u32 c = 0; c < count; c += step) ctas.push_back(c);
    for (u32 cta : ctas) {
        WarpState st;
        st.ctaid = cta;
        st.shared_default = [](u32 a) { return SmallHalf(a) | (SmallHalf(a * 7 + 3) << 16); };
        st.cbuf = [](u32 b, u32 o) { return 0x1000u * b + o; };
        st.global_default = [](u64 a) { return static_cast<u32>(a * 3); };
        for (u32 lane = 0; lane < 32; ++lane) st.preds[lane] = {true, false, true, false, true, false, true};
        for (size_t i = 0; i < lowered.instructions.size(); ++i) {
            const u64 word = lowered.instructions[i];
            const auto opcode = Shader::Maxwell::Decode(word);
            if (opcode == Shader::Maxwell::Opcode::EXIT || opcode == Shader::Maxwell::Opcode::BRA) continue;
            Shader::ObjectPool<IR::Inst> pool;
            IR::Block block{pool};
            EmptyEnvironment env;
            Shader::Degradations degradations;
            Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
            switch (opcode) {
#define INST(name, cute, encode) case Shader::Maxwell::Opcode::name: visitor.name(word); break;
#include "shader_recompiler/frontend/maxwell/maxwell.inc"
#undef INST
            }
            Run(block, st);
        }
        u32 xmin = ~0u, xmax = 0, ymin = ~0u, ymax = 0;
        u64 amin = ~0ull, amax = 0; for (auto& [k, v] : st.global_written) if (k.first == 0) { amin = std::min(amin, k.second); amax = std::max(amax, k.second); }
        if (std::getenv("S7_ALL")) std::printf("cta %u store0 [%llx..%llx]\n", cta, (unsigned long long)amin, (unsigned long long)amax);
        for (auto& f : st.fetches) if (true) { xmin = std::min(xmin, f[1]); xmax = std::max(xmax, f[1]); ymin = std::min(ymin, f[2]); ymax = std::max(ymax, f[2]); }
        std::printf("cta %4u: fetches/lane0 x[%d..%d] y[%d..%d]; stores(lane0)=%zu", cta, (int)xmin, (int)xmax, (int)ymin, (int)ymax,
                    (size_t)std::count_if(st.global_written.begin(), st.global_written.end(), [](auto& kv) { return kv.first.first == 0; }));
        std::printf("\n");
    }
}

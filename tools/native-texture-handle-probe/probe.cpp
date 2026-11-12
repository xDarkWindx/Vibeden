// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Investigation tool for S13 (docs/native-shader-gaps.md): translates dumped .ash programs with the real translator and
// reports the TexturePass outcome and, for each handle the Tracker cannot resolve, the shape of its expression. Not a
// harness: it asserts nothing. Cbuf values read as zero (the dump has none), which only matters for the array-bounds check.
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <tuple>
#include <string>
#include <vector>
#include "common/settings.h"
#include "shader_recompiler/environment.h"
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"
#include "shader_recompiler/frontend/ampere/program_address_map.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/ir_emitter.h"
#include "shader_recompiler/frontend/maxwell/control_flow.h"
#include "shader_recompiler/frontend/maxwell/translate_program.h"
#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/ir_opt/passes.h"
#include "shader_recompiler/ir_opt/buffer_texture.h"
#include "shader_recompiler/object_pool.h"
#include "brx_tables.h"
using namespace Shader;
IR::Program TranslateUpToTexture(ObjectPool<IR::Inst>&, ObjectPool<IR::Block>&, Environment&, Maxwell::Flow::CFG&, const HostTranslateInfo&);
class Env final : public Environment {
public:
    Env(std::vector<u64> c, Stage s, std::map<std::pair<u32, u32>, u32> brx_words = {})
        : code(std::move(c)), brx(std::move(brx_words)) { stage = s; start_address = 0; is_proprietary_driver = true; }
    bool HasNativeRegisterCopies() const override { return Ampere::HasNativeAddressMap(code); }
    u64 ReadInstruction(u32 a) override { return code.at(a / 8); }
    u32 TranslateProgramAddress(u32 a) const override { if (!Ampere::HasNativeAddressMap(code)) return a; auto t = Ampere::NativeProgramAddress(code, a); if (!t) throw std::logic_error("bad target"); return *t; }
    u32 ReadCbufValue(u32 b, u32 o) override {
        reads.insert({b, o});
        // The BRX tables first (S15.21): the words the program's indirect branches read at run time.
        if (const auto table = brx.find({b, o}); table != brx.end()) return table->second;
        const auto it = Words().find({b, o});
        return it == Words().end() ? 0U : it->second;
    }
    // CBUF_WORDS="<bank>:<offset>=<value>,..." (decimal or 0x): constant buffer words to answer instead of zero, for the size
    // word of a table root (S13d, S13.43: the Ocarina form A reads its table at cb0+1312, size word at cb0+1320).
    static const std::map<std::pair<u32, u32>, u32>& Words() {
        static const std::map<std::pair<u32, u32>, u32> words = [] {
            std::map<std::pair<u32, u32>, u32> parsed;
            const char* text = std::getenv("CBUF_WORDS");
            std::string all = text ? text : "";
            size_t at = 0;
            while (at < all.size()) {
                const size_t end = std::min(all.find(',', at), all.size());
                const std::string item = all.substr(at, end - at);
                u32 bank{}, offset{}, value{};
                const size_t colon = item.find(':'), equal = item.find('=');
                if (colon == std::string::npos || equal == std::string::npos || equal < colon) {
                    std::fprintf(stderr, "CBUF_WORDS: malformed item '%s'\n", item.c_str());
                    std::exit(2);
                }
                bank = static_cast<u32>(std::stoul(item.substr(0, colon), nullptr, 0));
                offset = static_cast<u32>(std::stoul(item.substr(colon + 1, equal - colon - 1), nullptr, 0));
                value = static_cast<u32>(std::stoul(item.substr(equal + 1), nullptr, 0));
                parsed[{bank, offset}] = value;
                at = end + 1;
            }
            return parsed;
        }();
        return words;
    }
    TextureType ReadTextureType(u32) override { return TextureType::Color2D; }
    TexturePixelFormat ReadTexturePixelFormat(u32) override { return {}; }
    bool IsTexturePixelFormatInteger(u32) override { return false; }
    u32 ReadViewportTransformState() override { return 1; }
    u32 TextureBoundBuffer() const override { return 2; }
    u32 LocalMemorySize() const override { return 0; }
    u32 SharedMemorySize() const override { return 0; }
    std::array<u32, 3> WorkgroupSize() const override { return {}; }
    bool HasHLEMacroState() const override { return false; }
    std::optional<ReplaceConstant> GetReplaceConstBuffer(u32, u32) override { return {}; }
    void Dump(u64, u64) override {}
    std::vector<u64> code;
    std::map<std::pair<u32, u32>, u32> brx;
    std::set<std::pair<u32,u32>> reads;
};
static std::string Shape(IR::Value v, int depth, std::set<const IR::Inst*>& seen) {
    v = v.Resolve();
    if (v.IsImmediate()) return v.Type() == IR::Type::U32 ? "#" + std::to_string(v.U32()) : (v.Type() == IR::Type::U1 ? (v.U1() ? "true" : "false") : "imm");
    auto* i = v.InstRecursive();
    std::string s{IR::NameOf(i->GetOpcode())};
    if (depth <= 0) return s + "(..)";
    if (!seen.insert(i).second && i->GetOpcode() != IR::Opcode::GetCbufU32) return s + "(*)";
    if (i->GetOpcode() == IR::Opcode::GetCbufU32) return s + "(" + Shape(i->Arg(0), 0, seen) + "," + Shape(i->Arg(1), 0, seen) + ")";
    if (i->GetOpcode() == IR::Opcode::GetCbufU32x2) return s + "(" + Shape(i->Arg(0), 0, seen) + "," + Shape(i->Arg(1), 0, seen) + ")";
    s += "(";
    for (size_t a = 0; a < i->NumArgs(); ++a) { if (a) s += ","; s += Shape(i->Arg(a), depth - 1, seen); }
    return s + ")";
}
// The operations that keep an index expression from being made of constants and constant buffer words: the ones the scan
// does not accept whose operands it does (the smallest failing nodes), sorted and joined.
static void Blockers(IR::Value v, std::set<std::string>& out, std::set<const IR::Inst*>& seen, int depth = 0) {
    v = v.Resolve();
    if (v.IsImmediate() || depth > 64) return;
    auto* i = v.InstRecursive();
    if (!seen.insert(i).second) return;
    u32 budget = 4096;
    if (Optimization::BufferTexture::UniformExpression(v, budget)) return;
    bool operands_ok = true;
    for (size_t a = 0; a < i->NumArgs(); ++a) {
        auto arg = i->Arg(a).Resolve();
        u32 arg_budget = 4096;
        if (!arg.IsImmediate() && !Optimization::BufferTexture::UniformExpression(arg, arg_budget)) {
            operands_ok = false;
            Blockers(arg, out, seen, depth + 1);
        }
    }
    if (operands_ok) out.insert(std::string(IR::NameOf(i->GetOpcode())));
}
static std::string WhyNotUniform(IR::Value v) {
    std::set<std::string> blockers; std::set<const IR::Inst*> seen;
    Blockers(v, blockers, seen);
    std::string text;
    for (const auto& name : blockers) text += (text.empty() ? "" : " + ") + name;
    return text;
}
int main(int argc, char** argv) {
    bool verbose = argc > 2 && std::strcmp(argv[2], "-v") == 0;
    std::map<std::string, int> outcomes, shapes;
    int form_uses[5]{}, form_programs[5]{};
    std::map<std::string,int> unsup; std::map<std::string, std::set<std::string>> unsup_prog; std::map<std::string, std::string> example; std::map<std::string, std::set<std::string>> fam;
    int total = 0;
    // S13c (S13.28): what each use of a buffer-backed handle becomes, by the same decision TexturePass takes.
    int uses_total = 0, uses_single = 0, programs_with_uses = 0, programs_all_single = 0, programs_some_single = 0, programs_no_single = 0;
    int max_descriptors = 0, vertex_with_uses = 0, vertex_with_single = 0;
    std::map<std::string, int> not_single_reason, descriptors_histogram, nodes_histogram, table_strides, table_layouts;
    std::vector<std::filesystem::path> files;
    for (auto& e : std::filesystem::directory_iterator(argv[1])) {
        auto n = e.path().filename().string();
        if (std::getenv("FILTER") && n.find(std::getenv("FILTER")) == std::string::npos) continue;
        if (n.size() > 7 && (n.ends_with("_fs.ash") || n.ends_with("_vs.ash"))) files.push_back(e.path());
        // S15.21: the programs with indirect branches, dumped as native code with their tables (shader_environment.cpp).
        if (n.find("_brx_stage") != std::string::npos && n.ends_with(".bin")) files.push_back(e.path());
    }
    int brx_programs = 0, brx_lowering_refused = 0;
    BrxCheck brx_total{};
    std::map<std::string, int> brx_errors;
    std::sort(files.begin(), files.end());
    for (auto& p : files) {
        auto n = p.filename().string();
        Stage stage = n.ends_with("_fs.ash") ? Stage::Fragment : Stage::VertexB;
        std::ifstream f(p, std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(f)), {});
        std::vector<u64> code(0x50 / 8);
        std::map<std::pair<u32, u32>, u32> brx_words;
        if (n.find("_brx_stage") != std::string::npos) {
            // Native code: lowered as the emulator does (shader_environment.cpp, LowerNativeCode), behind a zeroed header,
            // with the address map after it; then the tables where the Maxwell tracker reads them.
            ++brx_programs;
            const BrxFile brx_file = ReadBrxFile(p);
            const char digit = n[n.find("_brx_stage") + 10];
            stage = brx_file.header == 0 ? Stage::Compute : digit == '4' ? Stage::Fragment
                  : digit == '3' ? Stage::Geometry : Stage::VertexB;
            std::vector<Ampere::Instruction> native(bytes.size() / sizeof(Ampere::Instruction));
            std::memcpy(native.data(), bytes.data(), native.size() * sizeof(Ampere::Instruction));
            const auto lowered = Ampere::LowerToMaxwell(native, {}, true, stage == Stage::Geometry, brx_file.header);
            if (!lowered) {
                ++brx_lowering_refused;
                ++total;
                outcomes["lowering: " + std::string(lowered.error)]++;
                continue;
            }
            std::vector<u32> word_of_lowered;
            for (const u64 instruction : lowered.instructions) {
                if ((code.size() * sizeof(u64)) % 32 == 0) code.push_back(0);
                word_of_lowered.push_back(static_cast<u32>(code.size()));
                code.push_back(instruction);
            }
            code.push_back(0);
            Ampere::AppendNativeAddressMap(code, lowered.source_instruction_offsets);
            Env tracker_env{code, stage};
            const BrxCheck check = PlaceBrxTables(tracker_env, brx_words, brx_file, lowered.instructions,
                                                  lowered.source_instruction_offsets, word_of_lowered);
            brx_total.tables += check.tables;
            brx_total.tracked += check.tracked;
            brx_total.targets_word += check.targets_word;
            brx_total.targets_base += check.targets_base;
            if (!check.error.empty()) ++brx_errors[check.error];
        } else {
            size_t words = bytes.size() / 8;
            size_t at = code.size();
            code.resize(at + words);
            std::memcpy(code.data() + at, bytes.data(), words * 8);
        }
        Env env{code, stage, brx_words};
        ObjectPool<Maxwell::Flow::Block> flow_pool; ObjectPool<IR::Inst> inst_pool; ObjectPool<IR::Block> block_pool;
        HostTranslateInfo host;
        host.support_int64 = host.support_float64 = host.support_float16 = true;
        host.support_buffer_texture_handles = true;
        // S13.11: the forms that need the null descriptor are judged with it unless NULL_DESCRIPTOR=0.
        host.support_null_descriptor = !std::getenv("NULL_DESCRIPTOR") || std::atoi(std::getenv("NULL_DESCRIPTOR")) != 0;
        host.min_ssbo_alignment = 16;
        // S13d (S13.43): the device limits the pass compares a table with. Zero (the default here) refuses every table;
        // DEVICE_LIMIT=<n> sets the three descriptor limits, else the translator's fallback policy applies.
        if (const char* limit = std::getenv("DEVICE_LIMIT")) {
            host.max_per_stage_descriptor_sampled_images = host.max_descriptor_set_sampled_images =
                host.max_descriptor_set_samplers = host.max_per_stage_resources = static_cast<u32>(std::stoul(limit, nullptr, 0));
        }
        host.ApplyDescriptorLimitPolicy();
        // S15.21: FLOAT_ARM=accept judges as the policy texture_handle_float_arm=accept (unset or refuse: the refusal).
        host.accept_float_handle_arm = std::getenv("FLOAT_ARM") && std::string{std::getenv("FLOAT_ARM")} == "accept";
        ++total;
        try {
            Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
            auto program = Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, host);
            outcomes["ok"]++;
        } catch (const std::exception& e) {
            std::string m = e.what();
            std::string key = m.substr(0, m.find(" after "));
            if (key.size() > 200) key.resize(200);
            outcomes[key]++;
            if (m.find("Unresolved buffer-backed") != std::string::npos || m.find("Buffer-backed texture") != std::string::npos) {
                // second run, up to the texture pass, to get the shape
                ObjectPool<Maxwell::Flow::Block> flow2; ObjectPool<IR::Inst> ip2; ObjectPool<IR::Block> bp2;
                Env env2{code, stage, brx_words};
                try {
                    Maxwell::Flow::CFG cfg2{env2, flow2, 0x50};
                    // replicate TranslateProgram up to GlobalMemoryToStorageBufferPass
                    
                    auto program = TranslateUpToTexture(ip2, bp2, env2, cfg2, host);
                    Optimization::BufferTexture::Tracker tracker{program, host.accept_float_handle_arm};
                    for (auto* block : program.blocks) for (auto& inst : block->Instructions()) {
                        switch (inst.GetOpcode()) {
                        case IR::Opcode::BindlessImageSampleImplicitLod: case IR::Opcode::BindlessImageSampleExplicitLod:
                        case IR::Opcode::BindlessImageSampleDrefImplicitLod: case IR::Opcode::BindlessImageSampleDrefExplicitLod:
                        case IR::Opcode::BindlessImageGather: case IR::Opcode::BindlessImageGatherDref:
                        case IR::Opcode::BindlessImageFetch: case IR::Opcode::BindlessImageQueryDimensions:
                        case IR::Opcode::BindlessImageQueryLod: case IR::Opcode::BindlessImageGradient: break;
                        default: continue;
                        }
                        if (tracker.FindForUse(inst.Arg(0), block)) {
                            auto fl = inst.Flags<IR::TextureInstInfo>();
                            bool query = inst.GetOpcode() == IR::Opcode::BindlessImageQueryDimensions;
                            if (!query) {
                                // The verdict of the pass's own table (BufferTexture::Support), per pair.
                                const auto support = Optimization::BufferTexture::Support(inst.GetOpcode(), fl.type, fl.is_depth.Value() != 0, host.support_null_descriptor);
                                const char* verdict = support == Optimization::BufferTexture::SampleSupport::Accepted ? "accepted" :
                                                      support == Optimization::BufferTexture::SampleSupport::NeedsNullDescriptor ? "needs the null descriptor" : "refused";
                                std::string k = std::string(verdict) + ": " + std::string(IR::NameOf(inst.GetOpcode())) + " type=" + std::to_string((int)fl.type.Value()) + (fl.is_depth.Value() ? " depth" : "") + (fl.has_lod_clamp.Value() ? " lodclamp" : "");
                                unsup[k]++; unsup_prog[k].insert(n);
                            }
                            continue;
                        }
                        if (!Optimization::BufferTexture::ContainsLoadedHandle(inst.Arg(0))) continue;
                        std::set<const IR::Inst*> seen;
                        auto s = Shape(inst.Arg(0), std::getenv("DEPTH") ? std::atoi(std::getenv("DEPTH")) : 6, seen);
                        shapes[s]++; { std::string k = s.find(",SelectU32(INotEqual(BitwiseAnd32(GetCbufU32(..),#3221225472)") != std::string::npos ? "B2 select of two addresses inside the load address" : s.rfind("SelectU32(VoteAny(true),ShuffleIndex",0)==0 ? "B select(vote_any(true), shuffle(first active lane, load))" : s.rfind("SelectU32(VoteAny",0)==0 ? "B? other vote" : s.rfind("CompositeExtractU32x4(LoadStorage128",0)==0 ? "A load128 component, direct" : s.rfind("Phi(",0)==0 ? "A phi" : "other " + s.substr(0,30); fam[k].insert(n); }
                        if (!example.count(s)) example[s] = n;
                        if (verbose) std::printf("%s %s\n", n.c_str(), s.c_str());
                    }
                    {
                        const auto& f = tracker.Forms();
                        form_uses[0] += f.next_record; form_uses[1] += f.uniform_wrapper; form_uses[2] += f.shift_product;
                        form_uses[3] += f.address_select; form_uses[4] += f.refused_non_uniform;
                        form_programs[0] += f.next_record != 0; form_programs[1] += f.uniform_wrapper != 0;
                        form_programs[2] += f.shift_product != 0; form_programs[3] += f.address_select != 0;
                        form_programs[4] += f.refused_non_uniform != 0;
                    }
                } catch (const std::exception& e2) { outcomes[std::string("probe-error: ") + e2.what()]++; }
            }
        }
        // The decision of TexturePass for every use of a buffer-backed handle of the program, whatever the outcome above.
        try {
            ObjectPool<Maxwell::Flow::Block> flow3; ObjectPool<IR::Inst> ip3; ObjectPool<IR::Block> bp3;
            Env env3{code, stage, brx_words};
            Maxwell::Flow::CFG cfg3{env3, flow3, 0x50};
            auto program = TranslateUpToTexture(ip3, bp3, env3, cfg3, host);
            Optimization::BufferTexture::Tracker tracker{program, host.accept_float_handle_arm};
            int uses = 0, singles = 0;
            // The identity Descriptors::Add gives a buffer-backed descriptor (texture_pass.cpp): type, depth, root (constant
            // buffer and offset), field, stride, size query and index program. A table's size and count are constant buffer
            // words the dump does not have, so two tables that differ only there count once (the one part left out).
            std::set<std::tuple<int, int, u32, u32, u32, u32, int, std::vector<u32>>> descriptors;
            for (auto* block : program.blocks) for (auto& inst : block->Instructions()) {
                switch (inst.GetOpcode()) {
                case IR::Opcode::BindlessImageSampleImplicitLod: case IR::Opcode::BindlessImageSampleExplicitLod:
                case IR::Opcode::BindlessImageSampleDrefImplicitLod: case IR::Opcode::BindlessImageSampleDrefExplicitLod:
                case IR::Opcode::BindlessImageGather: case IR::Opcode::BindlessImageGatherDref:
                case IR::Opcode::BindlessImageFetch: case IR::Opcode::BindlessImageQueryDimensions:
                case IR::Opcode::BindlessImageQueryLod: case IR::Opcode::BindlessImageGradient: break;
                default: continue;
                }
                const auto source = tracker.FindForUse(inst.Arg(0), block);
                if (!source) continue;
                ++uses;
                const auto fl = inst.Flags<IR::TextureInstInfo>();
                const int query = inst.GetOpcode() == IR::Opcode::BindlessImageQueryDimensions ? 1 : 0;
                u32 budget = 4096, nodes = 0;
                std::vector<u32> code_of_index;
                if (Optimization::BufferTexture::UniformExpression(source->index, budget) &&
                    Optimization::BufferTexture::BuildIndexProgram(source->index, code_of_index, nodes)) {
                    ++singles;
                    ++nodes_histogram[std::to_string(nodes)];
                    descriptors.insert({static_cast<int>(fl.type.Value()), fl.is_depth.Value() ? 1 : 0, source->cbuf_index, source->cbuf_offset, source->offset, source->stride, query, code_of_index});
                } else {
                    auto why = WhyNotUniform(source->index);
                    not_single_reason[why.empty() ? "a program of more than 64 nodes" : why]++;
                    ++table_strides[std::to_string(source->stride)];
                    // S13d (S13.43): what the count of a table is made from: the root, the field of the handle, the stride
                    // and the exclusion fields (offset, mask, value, equal or not), with CBUF_WORDS as the reader.
                    std::string layout = "cb" + std::to_string(source->cbuf_index) + "+" + std::to_string(source->cbuf_offset) +
                                         " field " + std::to_string(source->offset) + " stride " + std::to_string(source->stride) + " exclusions";
                    const auto exclusions = tracker.Exclusions(*source, block, [&](u32 bank, u32 offset) -> std::optional<u32> {
                        return env3.ReadCbufValue(bank, offset);
                    });
                    bool any = false;
                    for (const auto& field : exclusions) {
                        if (!field.mask) continue;
                        char text[96];
                        std::snprintf(text, sizeof(text), " {%u, %#x, %#x, %s}", field.offset, field.mask, field.value, field.not_equal ? "!=" : "==");
                        layout += text;
                        any = true;
                    }
                    if (!any) layout += " none";
                    ++table_layouts[layout];
                    descriptors.insert({static_cast<int>(fl.type.Value()), fl.is_depth.Value() ? 1 : 0, source->cbuf_index, source->cbuf_offset, source->offset, source->stride, query, std::vector<u32>{~0U}});
                }
            }
            if (uses) {
                ++programs_with_uses; uses_total += uses; uses_single += singles;
                if (stage == Stage::VertexB) { ++vertex_with_uses; if (singles) ++vertex_with_single; }
                (singles == uses ? programs_all_single : singles ? programs_some_single : programs_no_single)++;
                max_descriptors = std::max<int>(max_descriptors, static_cast<int>(descriptors.size()));
                ++descriptors_histogram[std::to_string(descriptors.size())];
            }
        } catch (const std::exception& e3) { outcomes[std::string("decision-probe-error: ") + e3.what()]++; }
    }
    std::printf("programs: %d (FLOAT_ARM %s, CBUF_WORDS %s, DEVICE_LIMIT %s)\n", total,
                std::getenv("FLOAT_ARM") ? std::getenv("FLOAT_ARM") : "unset (refuse)", std::getenv("CBUF_WORDS") ? std::getenv("CBUF_WORDS") : "unset",
                std::getenv("DEVICE_LIMIT") ? std::getenv("DEVICE_LIMIT") : "unset (fallback policy)");
    for (auto& [k, v] : outcomes) std::printf("%5d  %s\n", v, k.c_str());
    // S15.21: the programs with indirect branches, and how their .txt targets relate to the words the CFG branches by.
    std::printf("== programs with indirect branches (_brx_stage*.bin): %d, refused by the lowering %d; tables %u, found by the "
                "Maxwell tracker %u; .txt targets equal to word/16 (what the Maxwell CFG resolves) in %u, to (word - base)/16 "
                "in %u\n", brx_programs, brx_lowering_refused, brx_total.tables, brx_total.tracked, brx_total.targets_word,
                brx_total.targets_base);
    for (auto& [k, v] : brx_errors) std::printf("%5d  table not placed: %s\n", v, k.c_str());
    std::printf("== sampling pairs of the programs the buffer-backed path refused, by verdict of the table (uses, programs; null descriptor %s)\n", std::getenv("NULL_DESCRIPTOR") && std::atoi(std::getenv("NULL_DESCRIPTOR")) == 0 ? "off" : "on"); for (auto& [k, v] : unsup) std::printf("%5d %4zu  %s\n", v, unsup_prog[k].size(), k.c_str());
    std::printf("== forms that acted on the second look (uses, programs): next-record %d %d, uniform-wrapper %d %d, shift-product %d %d, address-select %d %d; wrappers refused without a proof %d %d\n",
                form_uses[0], form_programs[0], form_uses[1], form_programs[1], form_uses[2], form_programs[2], form_uses[3], form_programs[3], form_uses[4], form_programs[4]);
    std::printf("== S13c decision per use (programs with a buffer-backed use %d, uses %d): one record %d, table %d\n", programs_with_uses, uses_total, uses_single, uses_total - uses_single);
    std::printf("== programs: every use one record %d, some %d, none %d; most descriptors in a program %d (the limit of the device is read by the pass)\n", programs_all_single, programs_some_single, programs_no_single, max_descriptors);
    // S13.33, S13c-B3: joining two vertex programs refuses a one-record descriptor of the second that changes its number.
    // The dump names programs by their own hash, so it does not say which vertex programs are joined; a vertex program
    // with a one-record use is the most the refusal could reach.
    std::printf("== vertex programs (_vs.ash) with a buffer-backed use %d, with a one-record use %d (what the refusal of a vertex join could reach)\n", vertex_with_uses, vertex_with_single);
    std::printf("== descriptors a program would have, by count (programs; identity of Descriptors::Add but the size and count of a table)\n"); for (auto& [k, v] : descriptors_histogram) std::printf("%5d  %s\n", v, k.c_str());
    std::printf("== why a use is not one record (uses)\n"); for (auto& [k, v] : not_single_reason) std::printf("%5d  %s\n", v, k.c_str());
    std::printf("== nodes of the index program (uses)\n"); for (auto& [k, v] : nodes_histogram) std::printf("%5d  %s\n", v, k.c_str());
    std::printf("== stride of the uses that stay tables (uses; the size of the table is the cbuf word, which the dump does not have)\n"); for (auto& [k, v] : table_strides) std::printf("%5d  %s\n", v, k.c_str());
    std::printf("== layout of the uses that stay tables (uses; root, handle field, stride, exclusion fields)\n"); for (auto& [k, v] : table_layouts) std::printf("%5d  %s\n", v, k.c_str());
    std::printf("== families (programs)\n"); for (auto& [k, v] : fam) std::printf("%5zu  %s\n", v.size(), k.c_str());
    std::printf("== distinct unresolved handle shapes (per use)\n");
    for (auto& [k, v] : shapes) std::printf("%5d  [%s] %s\n", v, example[k].c_str(), k.c_str());
}

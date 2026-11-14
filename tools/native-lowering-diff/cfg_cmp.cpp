// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Investigation tool (native-shader-gaps.md S15.16, S15.22): for every native program both barrier modes lower, compare the per-thread control flow the real
// Maxwell CFG builds, at native-instruction granularity, with BSSY/BSYNC/BREAK transparent, and the words each other
// native instruction emits (branch displacements masked). Prints one line per program: name same|diff <detail>.
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "shader_recompiler/environment.h"
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"
#include "shader_recompiler/frontend/ampere/program_address_map.h"
#include "shader_recompiler/frontend/maxwell/control_flow.h"
#include "shader_recompiler/object_pool.h"
#include "tables.h"
using namespace Shader;
using Native = Ampere::Instruction;

class Env final : public Environment {
public:
    Env(const std::vector<u64>& c, std::vector<u32> t) : code{c}, table{std::move(t)} {
        std::memset(&sph, 0, sizeof(sph)); stage = Stage::Compute; start_address = 0; is_proprietary_driver = true;
    }
    bool HasNativeRegisterCopies() const override { return true; }
    u64 ReadInstruction(u32 a) override { return code.at(a / 8); }
    u32 TranslateProgramAddress(u32 a) const override {
        auto t = Ampere::NativeProgramAddress(code, a);
        if (!t) throw std::logic_error("bad target"); return *t;
    }
    u32 ReadCbufValue(u32 bank, u32 offset) override {
        if (auto it = cbuf.find({bank, offset}); it != cbuf.end()) return it->second;
        return 0; // synthetic handle or constant: compilation only
    }
    TextureType ReadTextureType(u32) override { return TextureType::Color2D; }
    TexturePixelFormat ReadTexturePixelFormat(u32) override { return {}; }
    bool IsTexturePixelFormatInteger(u32) override { return false; }
    u32 ReadViewportTransformState() override { return 1; }
    u32 TextureBoundBuffer() const override { return 2; }
    u32 LocalMemorySize() const override { return 0x1000; }
    u32 SharedMemorySize() const override { return 0x8000; }
    std::array<u32, 3> WorkgroupSize() const override { return {64, 1, 1}; }
    bool HasHLEMacroState() const override { return false; }
    std::optional<ReplaceConstant> GetReplaceConstBuffer(u32, u32) override { return {}; }
    void Dump(u64, u64) override {}
    const std::vector<u64>& code; std::vector<u32> table; std::map<std::pair<u32, u32>, u32> cbuf;
};

static Ampere::LoweredProgram Lower(std::span<const Native> code, Ampere::BarrierMode mode) {
    u32 floor = 216;
    for (;;) {
        auto r = Ampere::LowerToMaxwellPass(code, {}, true, false, 0, floor, mode);
        if (r.uniform_floor_needed >= floor) return r;
        floor = r.uniform_floor_needed;
    }
}

struct Graph {
    std::set<std::pair<s64, s64>> edges; // native -> native, -1 = exit/return/kill sink
    std::map<u32, std::vector<u64>> words; // non-transparent native -> emitted words (branch displacement masked)
    std::string error;
};

static bool Transparent(const Native& n) {
    const u32 op = n.Bits(0, 12);
    return op == 0x945 || op == 0x941 || op == 0x942;
}

static Graph Build(std::span<const Native> native, const Ampere::LoweredProgram& lowered, const std::vector<BrxTable>& tables) {
    Graph g;
    std::vector<u64> code(0x50 / 8);
    std::map<u32, u32> word_to_lowered; // word index -> lowered instruction index
    std::map<u32, u32> lowered_to_word;
    for (u32 k = 0; k < lowered.instructions.size(); ++k) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        word_to_lowered[static_cast<u32>(code.size())] = k;
        lowered_to_word[k] = static_cast<u32>(code.size());
        code.push_back(lowered.instructions[k]);
    }
    code.push_back(0);
    Ampere::AppendNativeAddressMap(code, lowered.source_instruction_offsets);
    const auto& off = lowered.source_instruction_offsets;
    std::vector<s64> owner(lowered.instructions.size(), -1);
    for (u32 i = 0; i < off.size(); ++i) {
        const u32 end = i + 1 < off.size() ? off[i + 1] : static_cast<u32>(lowered.instructions.size());
        for (u32 k = off[i]; k < end; ++k) owner[k] = i;
    }
    for (u32 i = 0; i < off.size(); ++i) {
        if (Transparent(native[i])) continue;
        const u32 end = i + 1 < off.size() ? off[i + 1] : static_cast<u32>(lowered.instructions.size());
        auto& w = g.words[i];
        for (u32 k = off[i]; k < end; ++k) {
            u64 x = lowered.instructions[k];
            const u32 top = static_cast<u32>(x >> 52);
            if (top == 0xe24 || top == 0xe26 || top == 0xe25) x &= ~(u64{0xffffff} << 20);
            w.push_back(x);
        }
    }
    Env env{code, {}};
    if (auto e = FillTables(env, env.cbuf, tables, lowered.instructions, lowered.source_instruction_offsets, lowered_to_word); !e.empty()) {
        g.error = e; return g;
    }
    try {
        ObjectPool<Maxwell::Flow::Block> pool;
        Maxwell::Flow::CFG cfg{env, pool, 0x50};
        // Instruction lists per block.
        std::map<const Maxwell::Flow::Block*, std::vector<u32>> insts;
        for (const auto& function : cfg.Functions()) {
            for (const auto& block : function.blocks) {
                std::vector<u32> list;
                if (!block.begin.IsVirtual()) {
                    Maxwell::Location pc = block.begin;
                    const bool fallthrough = block.end_class == Maxwell::Flow::EndClass::Branch &&
                        block.branch_true && block.branch_false == nullptr &&
                        (block.branch_true->begin == block.end || block.branch_true->begin == block.end.Virtual());
                    const auto add = [&](Maxwell::Location at) {
                        const u32 w = at.Offset() / 8;
                        if (auto it = word_to_lowered.find(w); it != word_to_lowered.end()) list.push_back(it->second);
                    };
                    while (pc < block.end) { add(pc); ++pc; }
                    if (!fallthrough && block.end_class != Maxwell::Flow::EndClass::Exit &&
                        block.end_class != Maxwell::Flow::EndClass::Kill && block.end != block.begin)
                        add(block.end);
                    else if (!fallthrough && block.end == block.begin && block.end_class == Maxwell::Flow::EndClass::Branch)
                        add(block.end);
                }
                insts[&block] = list;
            }
        }
        // First non-transparent native reached from a block's start (through transparent instructions and empty blocks).
        std::function<void(const Maxwell::Flow::Block*, s64, std::set<const Maxwell::Flow::Block*>&)> reach;
        const auto successors = [&](const Maxwell::Flow::Block* b, s64 from, std::set<const Maxwell::Flow::Block*>& seen) {
            using EC = Maxwell::Flow::EndClass;
            if (b->end_class == EC::Exit || b->end_class == EC::Return || b->end_class == EC::Kill) g.edges.insert({from, -1});
            if (b->branch_true) reach(b->branch_true, from, seen);
            if (b->branch_false) reach(b->branch_false, from, seen);
            for (const auto& ib : b->indirect_branches) reach(ib.block, from, seen);
            if (b->return_block) reach(b->return_block, from, seen);
        };
        reach = [&](const Maxwell::Flow::Block* b, s64 from, std::set<const Maxwell::Flow::Block*>& seen) {
            const auto& list = insts[b];
            for (u32 k : list) {
                const s64 o = owner[k];
                if (o >= 0 && !Transparent(native[o])) { g.edges.insert({from, o}); return; }
            }
            if (!seen.insert(b).second) return;
            successors(b, from, seen);
        };
        for (const auto& [b, list] : insts) {
            // Sequential edges inside the block, between different non-transparent natives.
            s64 last = -2;
            for (u32 k : list) {
                const s64 o = owner[k];
                if (o < 0 || Transparent(native[o])) continue;
                if (last >= -1 && last != o) g.edges.insert({last, o});
                last = o;
            }
            if (last >= 0) { std::set<const Maxwell::Flow::Block*> seen{b}; successors(b, last, seen); }
        }
    } catch (const std::exception& e) {
        g.error = e.what();
    }
    return g;
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    for (const auto& entry : std::filesystem::directory_iterator(argv[1])) {
        const auto path = entry.path();
        const auto name = path.filename().string();
        if (path.extension() != ".bin") continue;
        const bool brx = name.find("_brx_stage") != std::string::npos;
        // The accepted native dumps ("_accepted_stage") are the bulk of a corpus (1,448 of 1,491 programs of the archive):
        // a filter that left them out measured only the programs the token mode had refused (S16.39, "Lacuna de ferramenta").
        const bool taken = name.find("_rejected_at_") != std::string::npos || name.find("_accepted_stage") != std::string::npos;
        if (!brx && !taken) continue;
        std::ifstream f(path, std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(f)), {});
        std::vector<Native> native(bytes.size() / 16);
        std::memcpy(native.data(), bytes.data(), native.size() * 16);
        const std::vector<BrxTable> table = brx ? ReadTables(path) : std::vector<BrxTable>{};
        const auto a = Lower(native, Ampere::BarrierMode::Tokens), b = Lower(native, Ampere::BarrierMode::NoOp);
        if (!a || !b) { std::printf("%s skip tokens=%s noop=%s\n", name.c_str(), a ? "OK" : "REJ", b ? "OK" : "REJ"); continue; }
        if (b.barrier_noops == 0) { std::printf("%s nobarrier\n", name.c_str()); continue; }
        Graph ga = Build(native, a, table), gb = Build(native, b, table);
        if (!ga.error.empty() || !gb.error.empty()) {
            std::printf("%s cfgerror tokens=[%s] noop=[%s]\n", name.c_str(), ga.error.c_str(), gb.error.c_str());
            continue;
        }
        // A predicated instruction becomes a conditional block whose skip edge the CFG may attach to a different
        // block in each mode; close both graphs over "through a predicated non-control instruction".
        const auto close = [&](std::set<std::pair<s64, s64>> e) {
            const auto predicated = [&](s64 j) {
                if (j < 0) return false;
                const u32 op = native[j].Bits(0, 12), pred = native[j].Bits(12, 4);
                const bool control = op == 0x947 || op == 0x949 || op == 0x958 || op == 0x94d || op == 0x944 || op == 0x950;
                return pred != 7 && !control;
            };
            for (bool changed = true; changed;) {
                changed = false;
                std::vector<std::pair<s64, s64>> add;
                for (const auto& [i, j] : e)
                    if (predicated(j)) for (auto it = e.lower_bound({j, -2}); it != e.end() && it->first == j; ++it) add.push_back({i, it->second});
                for (const auto& x : add) changed |= e.insert(x).second;
            }
            return e;
        };
        ga.edges = close(ga.edges);
        gb.edges = close(gb.edges);
        const bool same_words = ga.words == gb.words;
        const bool same_edges = ga.edges == gb.edges;
        std::printf("%s %s words=%s edges=%s n=%zu/%zu\n", name.c_str(), same_words && same_edges ? "same" : "diff",
                    same_words ? "same" : "diff", same_edges ? "same" : "diff", ga.edges.size(), gb.edges.size());
        if (!same_edges && argc > 2) {
            for (auto& e : ga.edges) if (!gb.edges.count(e)) std::printf("  only-tokens %lld -> %lld\n", (long long)e.first, (long long)e.second);
            for (auto& e : gb.edges) if (!ga.edges.count(e)) std::printf("  only-noop %lld -> %lld\n", (long long)e.first, (long long)e.second);
        }
    }
}

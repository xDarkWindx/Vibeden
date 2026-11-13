// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Shared by the bit measurements of the native lowering (bitprobe.cpp, isa_bits.cpp; native-shader-gaps.md S16.12):
// the native programs of a dump, deduplicated by content, and the lowering in one of the modes hash.cpp names.
//
// The dump repeats a program under several file names (an indirect-branch capture and a refusal of the same base):
// a program here is a distinct (content, base address) pair, since the lowering reads the address. The 1420 files of
// the 2026-11-13 corpus hold 1394 of them (334 distinct contents). Every count of these tools is over these programs;
// `copies` says how many files held each one.
#pragma once
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"
#include "corpus.h"

namespace Probe {
using Shader::Ampere::Instruction;
using Shader::Ampere::LoweredProgram;

struct Program {
    std::string name;  ///< first file name (sorted) that holds this content
    std::string title; ///< first 16 hex digits of the name
    std::vector<Instruction> code;
    u64 address{};     ///< the program base from the file name, as the emulator passes it
    u32 copies{};      ///< files of the dump with this content
};

inline std::vector<Program> LoadCorpus(const std::filesystem::path& dir) {
    // The files as corpus.h reads them (the one reader of this folder), then sorted by name so that the first file of
    // each content names it.
    std::vector<std::pair<std::string, std::vector<Instruction>>> files;
    ForEachNativeProgram<Instruction>(dir, false, [&](const std::string& name, const std::vector<Instruction>& code) {
        files.emplace_back(name, code);
    });
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<Program> programs;
    std::map<std::string, size_t> by_content;
    for (auto& [name, code] : files) {
        std::string bytes(code.size() * sizeof(Instruction), '\0');
        std::memcpy(bytes.data(), code.data(), bytes.size());
        // The address is part of the identity: the lowering reads it (relative branches, BRX tables).
        const u64 address = std::strtoull(name.c_str() + name.find("_native_") + 8, nullptr, 16);
        const std::string key = bytes + '\0' + std::to_string(address);
        if (const auto it = by_content.find(key); it != by_content.end()) {
            ++programs[it->second].copies;
            continue;
        }
        by_content.emplace(key, programs.size());
        programs.push_back(Program{name, name.substr(0, 16), std::move(code), address, 1});
    }
    return programs;
}

/// "s<0|1>g<0|1>b<0|1|N>" as hash.cpp prints it: spills, geometry, and the barrier mode (b0 tokens only, b1 the
/// emulator's NoOp fallback, bN NoOp forced with the uniform-floor retries).
struct Mode {
    bool spills = true, geometry = true;
    char barrier = '1';
    std::string text = "s1g1b1";
};

inline std::optional<Mode> ParseMode(const std::string& text) {
    if (text.size() != 6 || text[0] != 's' || text[2] != 'g' || text[4] != 'b') return std::nullopt;
    if ((text[1] != '0' && text[1] != '1') || (text[3] != '0' && text[3] != '1')) return std::nullopt;
    if (text[5] != '0' && text[5] != '1' && text[5] != 'N') return std::nullopt;
    return Mode{text[1] == '1', text[3] == '1', text[5], text};
}

inline std::vector<Mode> ParseModes(const std::string& list) {
    std::vector<Mode> modes;
    for (size_t at = 0; at <= list.size();) {
        const size_t end = std::min(list.find(',', at), list.size());
        const auto mode = ParseMode(list.substr(at, end - at));
        if (!mode) {
            std::fprintf(stderr, "bad mode '%s' (s<0|1>g<0|1>b<0|1|N>)\n", list.substr(at, end - at).c_str());
            std::exit(2);
        }
        modes.push_back(*mode);
        at = end + 1;
    }
    return modes;
}

inline LoweredProgram Lower(const std::vector<Instruction>& code, u64 address, const Mode& mode) {
    // As shader_environment.cpp lists them: the offset of every trap instruction.
    std::vector<u32> traps;
    for (u32 index = 0; index < code.size(); ++index)
        if (code[index].Bits(0, 12) == 0x95c) traps.push_back(index * sizeof(Instruction));
    if (mode.barrier != 'N')
        return Shader::Ampere::LowerToMaxwell(code, traps, mode.spills, mode.geometry, address, mode.barrier == '1');
    u32 floor = 216; // LowerToMaxwell's uniform-floor retry, in the forced NoOp mode (hash.cpp ForcedMode)
    for (;;) {
        auto result = Shader::Ampere::LowerToMaxwellPass(code, traps, mode.spills, mode.geometry, address, floor,
                                                         Shader::Ampere::BarrierMode::NoOp);
        if (result.uniform_floor_needed >= floor) return result;
        floor = result.uniform_floor_needed;
    }
}

/// Every member equal (the structured binding stops compiling when LoweredProgram gains or loses one).
inline bool Same(const LoweredProgram& x, const LoweredProgram& y) {
    const auto& [a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13] = x;
    const auto& [b0, b1, b2, b3, b4, b5, b6, b7, b8, b9, b10, b11, b12, b13] = y;
    return a0 == b0 && a1 == b1 && a2 == b2 && a3 == b3 && a4 == b4 && a5 == b5 && a6 == b6 && a7 == b7 && a8 == b8 &&
           a9 == b9 && a10 == b10 && a11 == b11 && a12 == b12 && a13 == b13;
}

/// The encoding bits below the scheduling field (0..104), the identity of an instruction for sampling.
struct Encoding {
    u32 w[4];
    explicit Encoding(const Instruction& inst)
        : w{inst.words[0], inst.words[1], inst.words[2], inst.words[3] & 0x1ffU} {}
    bool operator<(const Encoding& o) const { return std::lexicographical_compare(w, w + 4, o.w, o.w + 4); }
};

inline bool BitSet(const Instruction& inst, int bit) { return (inst.words[bit / 32] >> (bit % 32)) & 1U; }

inline std::string Ranges(const std::vector<int>& sorted_bits) {
    std::string out;
    for (size_t a = 0; a < sorted_bits.size();) {
        size_t b = a;
        while (b + 1 < sorted_bits.size() && sorted_bits[b + 1] == sorted_bits[b] + 1) ++b;
        if (!out.empty()) out += ',';
        out += std::to_string(sorted_bits[a]);
        if (b != a) out += '-' + std::to_string(sorted_bits[b]);
        a = b + 1;
    }
    return out.empty() ? "-" : out;
}
} // namespace Probe

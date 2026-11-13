// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Investigation tool (native-shader-gaps.md S16.2, S16-D2, S16.8): runs the test-only scratch collision checker
// (src/tests/video_core/native_lowering/scratch_collision.h) over every native program of a dump
// (<title>_native_<base>_*.bin), lowered as the emulator does (barrier_noop_fallback on, the traps and address as
// hash.cpp takes them), with register spills off and on and geometry off and on. One line per collision, deduplicated
// over the four modes (the modes that show it listed), then the totals by kind, native opcode and register, and the
// Maxwell encodings the checker does not know (checked for nothing).
// Build and run: g++ -std=c++20 -O1 -I src tools/native-lowering-diff/scratch_check.cpp -o scratch_check
//                ./scratch_check <dump dir>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <tuple>
#include <vector>
#include "tests/video_core/native_lowering/scratch_collision.h"
#include "corpus.h"

namespace {
namespace Check = Shader::Ampere::LoweringCheck;

const char* UseName(Check::NativeUse use) {
    return use == Check::NativeUse::Read ? "read-next" : use == Check::NativeUse::Written ? "written-next" : "unused-after";
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <dump dir>\n", argv[0]);
        return 2;
    }
    // (file, native index, kind, reg) -> line and modes
    std::map<std::tuple<std::string, u32, int, u32>, std::pair<Check::Collision, std::string>> found;
    std::map<std::string, u32> unknown;
    u32 programs = 0, checked = 0;
    // The programs as corpus.h reads them, the reader the other tools of this folder share. The visit order does not
    // matter: the collisions are kept in a map keyed by file name.
    ForEachNativeProgram<Shader::Ampere::Instruction>(argv[1], false, [&](const std::string& name, const auto& code) {
        std::vector<u32> traps;
        for (u32 index = 0; index < code.size(); ++index)
            if (code[index].Bits(0, 12) == 0x95c) traps.push_back(index * sizeof(Shader::Ampere::Instruction));
        const u64 address = std::strtoull(name.c_str() + name.find("_native_") + 8, nullptr, 16);
        ++programs;
        for (bool spills : {false, true}) {
            for (bool geometry : {false, true}) {
                Shader::Ampere::LoweredProgram lowered;
                const auto check = Check::LowerAndCheck(code, traps, spills, geometry, address, true, &lowered);
                if (lowered) ++checked;
                for (const auto op : check.unknown_opcodes) ++unknown[std::string{Check::NameOf(op)}];
                char mode[8];
                std::snprintf(mode, sizeof(mode), "s%dg%d", spills, geometry);
                for (const auto& c : check.collisions) {
                    auto& slot = found[{name, c.native_index, static_cast<int>(c.kind), c.reg}];
                    if (slot.second.empty()) slot.first = c;
                    slot.second += slot.second.empty() ? mode : std::string{","} + mode;
                }
            }
        }
    });
    std::map<std::string, u32> by_kind, by_opcode, by_reg;
    for (const auto& [key, value] : found) {
        const auto& [file, index, kind, reg] = key;
        const auto& c = value.first;
        std::printf("%s offset 0x%x native 0x%03x R%u %s by %s (lowered word %u) %s [%s]\n", file.c_str(),
                    index * 16, c.native_opcode, reg, std::string{Check::NameOf(c.kind)}.c_str(),
                    std::string{Check::NameOf(c.writer)}.c_str(), c.lowered_index, UseName(c.next_native_use),
                    value.second.c_str());
        const std::string k{Check::NameOf(c.kind)};
        ++by_kind[k];
        char text[64];
        std::snprintf(text, sizeof(text), "%s 0x%03x", k.c_str(), c.native_opcode);
        ++by_opcode[text];
        std::snprintf(text, sizeof(text), "%s R%u", k.c_str(), reg);
        ++by_reg[text];
    }
    std::printf("programs %u, accepted lowerings checked %u (4 modes each), collisions %zu\n", programs, checked,
                found.size());
    for (const auto& [k, n] : by_kind) std::printf("kind %s: %u\n", k.c_str(), n);
    for (const auto& [k, n] : by_opcode) std::printf("by native opcode %s: %u\n", k.c_str(), n);
    for (const auto& [k, n] : by_reg) std::printf("by register %s: %u\n", k.c_str(), n);
    for (const auto& [k, n] : unknown) std::printf("unknown Maxwell encoding %s in %u lowerings\n", k.c_str(), n);
}

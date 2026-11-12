// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Investigation tool (native-shader-gaps.md S15.16, S15.22): a hash of the lowered words of every native program of a dump,
// with and without geometry, to compare two trees. BARRIER_NOOP_FALLBACK: the tree has the policy argument (pass it on).
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"
int main(int, char** argv) {
    for (const auto& entry : std::filesystem::directory_iterator(argv[1])) {
        const auto name = entry.path().filename().string();
        if (entry.path().extension() != ".bin") continue;
        std::ifstream f(entry.path(), std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(f)), {});
        std::vector<Shader::Ampere::Instruction> code(bytes.size() / 16);
        std::memcpy(code.data(), bytes.data(), code.size() * 16);
        for (bool geometry : {false, true}) {
#ifdef BARRIER_NOOP_FALLBACK
            auto r = Shader::Ampere::LowerToMaxwell(code, {}, true, geometry, 0x1000, true);
#else
            auto r = Shader::Ampere::LowerToMaxwell(code, {}, true, geometry, 0x1000);
#endif
            unsigned long long h = 1469598103934665603ULL;
            auto mix = [&](unsigned long long v) { h = (h ^ v) * 1099511628211ULL; };
            for (auto w : r.instructions) mix(w);
            for (auto o : r.source_instruction_offsets) mix(o);
            mix(r.source_size); mix(r.required_texture_buffer);
            std::printf("%s g%d %s %016llx %.*s\n", name.c_str(), geometry, r ? "OK" : "REJ", h, (int)r.error.size(), r.error.data());
        }
    }
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Investigation tool (native-shader-gaps.md S15.16, S15.22): a hash of the lowered words of every native program of a dump,
// with and without geometry, to compare two trees. BARRIER_NOOP_FALLBACK: the tree has the policy argument (pass it on).
#include <cstdio>
#include <string>
#include <vector>
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"
#include "corpus.h"
int main(int, char** argv) {
    ForEachNativeProgram<Shader::Ampere::Instruction>(argv[1], false, [](const std::string& name, const auto& code) {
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
    });
}

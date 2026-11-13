// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Runs one lowering implementation over every native program in a directory and prints, per file, whether it lowers
// and, when not, the offset, the 12-bit opcode and the reason of the refusal (S16.1). By default only the programs the
// emulator refused (<title>_native_<base>_rejected_at_<off>.bin); with LOWERING_DIFF_ALL set, every native .bin, the
// indirect-branch captures (brx_stage<N>.bin) included.
// Ours runs as the emulator does (register spills on, barrier_noop_fallback on, its policy default); EGLANTINE builds
// the reference forks that take LoweringOptions (Eglantine, and Fritchii fritchii-v5.8.4 4f5c531), with tensor on as
// their emulators pass it.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"
int main(int argc, char** argv) {
    const bool all = std::getenv("LOWERING_DIFF_ALL") != nullptr;
    for (const auto& entry : std::filesystem::directory_iterator(argv[1])) {
        const auto name = entry.path().filename().string();
        if (all ? (entry.path().extension() != ".bin" || name.find("_native_") == std::string::npos)
                : name.find("_rejected_at_") == std::string::npos)
            continue;
        std::ifstream f(entry.path(), std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(f)), {});
        std::vector<Shader::Ampere::Instruction> code(bytes.size() / 16);
        std::memcpy(code.data(), bytes.data(), code.size() * 16);
        // The program may carry trailing words after its end; LowerToMaxwell stops at the exit it finds.
#ifdef EGLANTINE
        Shader::Ampere::LoweringOptions o{}; o.tensor = true;
        auto r = Shader::Ampere::LowerToMaxwell(code, o);
#else
        auto r = Shader::Ampere::LowerToMaxwell(code, {}, true, false, 0, true);
#endif
        unsigned opcode = 0xfff;
        if (!r && r.error_offset / 16 < code.size()) {
            std::uint32_t low;
            std::memcpy(&low, bytes.data() + r.error_offset, 4);
            opcode = low & 0xfff;
        }
        if (r) std::printf("%s OK 0 -\n", name.c_str());
        else std::printf("%s REJ %x %03x %.*s\n", name.c_str(), r.error_offset, opcode, (int)r.error.size(), r.error.data());
    }
}

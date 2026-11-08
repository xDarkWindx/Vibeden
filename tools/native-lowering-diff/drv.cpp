// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Runs one lowering implementation over every native program in a directory and prints accept/reject per file.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"
int main(int argc, char** argv) {
    for (const auto& entry : std::filesystem::directory_iterator(argv[1])) {
        const auto name = entry.path().filename().string();
        if (name.find("_rejected_at_") == std::string::npos) continue;
        std::ifstream f(entry.path(), std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(f)), {});
        std::vector<Shader::Ampere::Instruction> code(bytes.size() / 16);
        std::memcpy(code.data(), bytes.data(), code.size() * 16);
        // The program may carry trailing words after its end; LowerToMaxwell stops at the exit it finds.
#ifdef EGLANTINE
        Shader::Ampere::LoweringOptions o{}; o.tensor = true;
        auto r = Shader::Ampere::LowerToMaxwell(code, o);
#else
        auto r = Shader::Ampere::LowerToMaxwell(code, {}, true, false, 0);
#endif
        std::printf("%s %s %x %.*s\n", name.c_str(), r ? "OK" : "REJ", r.error_offset,
                    (int)r.error.size(), r.error.data());
    }
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The native programs of an unzipped dump directory, read the one way the tools of this folder share (drv.cpp, hash.cpp,
// shadow_parity.cpp): every <title>_native_<base>_*.bin that dump_guest_shaders writes, or only the ones the emulator
// refused (<title>_native_<base>_rejected_at_<off>.bin). A program is its 16-byte instructions as the tree's
// Shader::Ampere::Instruction (std::array<u32, 4> in this tree and in the reference forks), trailing words included:
// the lowering stops at the exit it finds.
#pragma once
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

template <typename Instruction, typename Visit>
void ForEachNativeProgram(const std::filesystem::path& dir, bool rejected_only, Visit&& visit) {
    static_assert(sizeof(Instruction) == 16);
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        const auto name = entry.path().filename().string();
        if (entry.path().extension() != ".bin" || name.find("_native_") == std::string::npos) continue;
        if (rejected_only && name.find("_rejected_at_") == std::string::npos) continue;
        std::ifstream f(entry.path(), std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(f)), {});
        std::vector<Instruction> code(bytes.size() / 16);
        std::memcpy(code.data(), bytes.data(), code.size() * 16);
        visit(name, code);
    }
}

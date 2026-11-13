// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Investigation tool (native-shader-gaps.md S15.16, S15.22, S16.7): a digest of the lowering result of every native
// program of a dump (<title>_native_<base>_*.bin), to compare two trees or two commits of one tree.
//
// Default (S16-D1, the proof of a pure move): one line per program and mode with a 128-bit digest of the COMPLETE
// LoweredProgram (every member, read through a structured binding, so a member added to the struct stops this file
// from compiling until it is digested here too), followed by the acceptance, the error offset and the error text.
// Modes "s<spills>g<geometry>b<barrier>": register spills off/on (tests / emulator), geometry off/on, and the barrier
// modes: b0 LowerToMaxwell without barrier_noop_fallback, b1 with it (the emulator under its policy), bN the NoOp
// mode forced on every program (LowerToMaxwellPass with the same uniform-floor retries as LowerToMaxwell; not a mode
// the emulator calls directly, it covers the NoOp lowering for programs the token mode accepts). The traps are the
// ones the emulator lists (every 0x95c offset) and the code address the program base from the file name.
//
// LEGACY_WORDS: the old output (lowered words, offsets, size and texture buffer, geometry off and on), which compiles
// against any older tree; modes.sh uses it. BARRIER_NOOP_FALLBACK (legacy only): the tree has the policy argument.
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"
#include "corpus.h"

namespace {
#ifndef LEGACY_WORDS
// Two independent 64-bit hashes over the same sequence of values, every container prefixed with its length.
struct Digest {
    unsigned long long a = 1469598103934665603ULL, b = 0x9e3779b97f4a7c15ULL;
    void Mix(unsigned long long v) {
        for (int i = 0; i < 8; ++i) a = (a ^ ((v >> (i * 8)) & 0xff)) * 1099511628211ULL;
        unsigned long long z = b ^ v;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        b = (z ^ (z >> 31)) + 0x9e3779b97f4a7c15ULL;
    }
    void Mix(std::string_view text) {
        Mix(text.size());
        for (char c : text) Mix(static_cast<unsigned char>(c));
    }
};

void Print(const std::string& name, const char* mode, const Shader::Ampere::LoweredProgram& r) {
    // Every member, in declaration order; the binding fails to compile if the struct gains or loses one.
    const auto& [instructions, source_instruction_offsets, source_size, required_texture_buffer, uniform_floor_needed,
                 error_offset, error, relaxed_swizzled_moves, barrier_mode, barrier_noops, token_refusal,
                 token_refusal_offset] = r;
    Digest d;
    d.Mix(instructions.size());
    for (auto w : instructions) d.Mix(w);
    d.Mix(source_instruction_offsets.size());
    for (auto o : source_instruction_offsets) d.Mix(o);
    d.Mix(source_size);
    d.Mix(required_texture_buffer);
    d.Mix(uniform_floor_needed);
    d.Mix(error_offset);
    d.Mix(error);
    d.Mix(relaxed_swizzled_moves);
    d.Mix(static_cast<unsigned long long>(barrier_mode));
    d.Mix(barrier_noops);
    d.Mix(token_refusal);
    d.Mix(token_refusal_offset);
    std::printf("%s %s %016llx%016llx %s %x %.*s\n", name.c_str(), mode, d.a, d.b, r ? "OK" : "REJ", error_offset,
                static_cast<int>(error.size()), error.data());
}

// LowerToMaxwell's uniform-floor retry, in one barrier mode (for the forced NoOp mode).
Shader::Ampere::LoweredProgram ForcedMode(std::span<const Shader::Ampere::Instruction> code,
                                          std::span<const u32> traps, bool spills, bool geometry, u64 address,
                                          Shader::Ampere::BarrierMode mode) {
    u32 floor = 216;
    for (;;) {
        auto result = Shader::Ampere::LowerToMaxwellPass(code, traps, spills, geometry, address, floor, mode);
        if (result.uniform_floor_needed >= floor) return result;
        floor = result.uniform_floor_needed;
    }
}
#endif
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <dump dir>\n", argv[0]);
        return 2;
    }
    // The programs as corpus.h reads them (every <title>_native_<base>_*.bin), the reader drv.cpp and shadow_parity.cpp share.
    ForEachNativeProgram<Shader::Ampere::Instruction>(argv[1], false, [&](const std::string& name, const auto& code) {
#ifdef LEGACY_WORDS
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
#else
        // As shader_environment.cpp lists them: the offset of every trap instruction.
        std::vector<u32> traps;
        for (u32 index = 0; index < code.size(); ++index)
            if (code[index].Bits(0, 12) == 0x95c) traps.push_back(index * sizeof(Shader::Ampere::Instruction));
        const size_t at = name.find("_native_") + 8;
        const u64 address = std::strtoull(name.c_str() + at, nullptr, 16);
        for (bool spills : {false, true}) {
            for (bool geometry : {false, true}) {
                char mode[16];
                for (bool fallback : {false, true}) {
                    std::snprintf(mode, sizeof(mode), "s%dg%db%d", spills, geometry, fallback);
                    Print(name, mode, Shader::Ampere::LowerToMaxwell(code, traps, spills, geometry, address, fallback));
                }
                std::snprintf(mode, sizeof(mode), "s%dg%dbN", spills, geometry);
                Print(name, mode, ForcedMode(code, traps, spills, geometry, address, Shader::Ampere::BarrierMode::NoOp));
            }
        }
#endif
    });
}

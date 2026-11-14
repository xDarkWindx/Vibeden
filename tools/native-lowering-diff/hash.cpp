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
// Form-bits mode (native-shader-gaps.md S16.14, policy native_form_bits): the second argument, "refuse" (the default)
// or "warn", is passed to every lowering. The line digests the members LoweredProgram had before the form-bits report
// (the first 12), exactly as before, so a baseline taken before the report still proves "nothing else changed" in
// both modes; with "report" as the third argument each line also carries the mode, form_bit_anomalies and a digest of
// form_bit_notes (the report members, all zero when nothing is flagged).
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

Shader::Ampere::FormBitsMode form_bits = Shader::Ampere::FormBitsMode::Refuse;
bool report = false;

void Print(const std::string& name, const char* mode, const Shader::Ampere::LoweredProgram& r) {
    // Every member, in declaration order; the binding fails to compile if the struct gains or loses one.
    const auto& [instructions, source_instruction_offsets, source_size, required_texture_buffer, uniform_floor_needed,
                 error_offset, error, relaxed_swizzled_moves, barrier_mode, barrier_noops, token_refusal,
                 token_refusal_offset, form_bit_anomalies, form_bit_notes] = r;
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
    std::string extra;
    if (report) {
        Digest notes;
        notes.Mix(form_bit_notes.size());
        for (const auto& note : form_bit_notes) {
            notes.Mix(note.offset);
            notes.Mix(note.opcode);
            for (const u32 word : note.words) notes.Mix(word);
            notes.Mix(note.reason);
        }
        char text[96];
        std::snprintf(text, sizeof(text), " %s %u %zu %016llx%016llx",
                      form_bits == Shader::Ampere::FormBitsMode::Warn ? "warn" : "refuse", form_bit_anomalies,
                      form_bit_notes.size(), notes.a, notes.b);
        extra = text;
    }
    std::printf("%s %s %016llx%016llx %s %x %.*s%s\n", name.c_str(), mode, d.a, d.b, r ? "OK" : "REJ", error_offset,
                static_cast<int>(error.size()), error.data(), extra.c_str());
}

// LowerToMaxwell's uniform-floor retry, in one barrier mode (for the forced NoOp mode).
Shader::Ampere::LoweredProgram ForcedMode(std::span<const Shader::Ampere::Instruction> code,
                                          std::span<const u32> traps, bool spills, bool geometry, u64 address,
                                          Shader::Ampere::BarrierMode mode) {
    u32 floor = 216;
    for (;;) {
        auto result = Shader::Ampere::LowerToMaxwellPass(code, traps, spills, geometry, address, floor, mode, form_bits);
        if (result.uniform_floor_needed >= floor) return result;
        floor = result.uniform_floor_needed;
    }
}

// The one list of modes: `--modes` prints it and the lowering loop below walks it, so the count and the names that
// proof.sh checks every program against cannot drift from the modes that are produced (S16.48). `barrier` is '0'
// (LowerToMaxwell without the policy), '1' (with it) or 'N' (the forced NoOp mode).
template <typename F>
void ForEachMode(F&& f) {
    for (bool spills : {false, true}) {
        for (bool geometry : {false, true}) {
            for (const char barrier : {'0', '1', 'N'}) {
                char mode[16];
                std::snprintf(mode, sizeof(mode), "s%dg%db%c", spills, geometry, barrier);
                f(static_cast<const char*>(mode), spills, geometry, barrier);
            }
        }
    }
}
#endif
} // namespace

int main(int argc, char** argv) {
#ifndef LEGACY_WORDS
    if (argc == 2 && std::strcmp(argv[1], "--modes") == 0) {
        ForEachMode([](const char* mode, bool, bool, char) { std::printf("%s\n", mode); });
        return 0;
    }
#endif
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <dump dir> [refuse|warn] [report] | --modes\n", argv[0]);
        return 2;
    }
#ifndef LEGACY_WORDS
    if (argc >= 3) {
        if (std::strcmp(argv[2], "warn") == 0) {
            form_bits = Shader::Ampere::FormBitsMode::Warn;
        } else if (std::strcmp(argv[2], "refuse") != 0) {
            std::fprintf(stderr, "form-bits mode '%s' is neither refuse nor warn\n", argv[2]);
            return 2;
        }
    }
    if (argc >= 4) {
        if (std::strcmp(argv[3], "report") != 0) {
            std::fprintf(stderr, "third argument '%s' is not report\n", argv[3]);
            return 2;
        }
        report = true;
    }
#endif
    // The programs as corpus.h reads them (every <title>_native_<base>_*.bin), the reader the tools of this folder share.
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
        ForEachMode([&](const char* mode, bool spills, bool geometry, char barrier) {
            if (barrier == 'N') {
                Print(name, mode, ForcedMode(code, traps, spills, geometry, address, Shader::Ampere::BarrierMode::NoOp));
            } else {
                Print(name, mode,
                      Shader::Ampere::LowerToMaxwell(code, traps, spills, geometry, address, barrier == '1', form_bits));
            }
        });
#endif
    });
}

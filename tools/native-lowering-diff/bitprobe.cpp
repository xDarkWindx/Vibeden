// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Bit probe of the native lowering (native-shader-gaps.md S16.9 M4 to M6, S16.12; run C's scratch probe made a tool).
// Question: for each opcode the lowering accepts in the dump, which instruction bits (12..104) can be flipped without
// changing the complete lowered result (an "ignored" bit: an instruction that differs there is lowered as this one).
//
// Method: in each accepted program (in the given mode), the instructions of the lowered extent (source_size); per
// 12-bit opcode, up to <samples> distinct encodings (bits 0..104), taken in sorted file order. Each bit 12..104 of the
// sample is flipped alone and the whole program lowered again; the bit is
//   ignored  the result is equal in every member (probe_corpus.h Same),
//   refused  the lowering now refuses the program,
//   decoded  the lowering accepts it and something differs.
// Then, against the ISA table (ampere_isa_table.h, Mesa NAK's SM70 field map): ignored bits the row names ("named
// ignored"), and bits the lowering decodes (flip changes the output, or the bit is set and clearing it is refused)
// that the row does not know ("decoded, ISA-unknown": the console may use a bit the desktop map lacks).
//
// Limits: a sample, not every encoding (bits ignored only in sub-forms outside the sample are missed, and a bit decoded
// only in another sub-form shows as "sometimes ignored"); one bit at a time (bits that only matter together are not
// seen); the modes given only (the emulator lowers in s1g1b1; BSSY/BSYNC/BREAK change meaning in bN); the opcode is the
// raw bits 0..11 (before the uniform remapping); the scheduling bits 105..127 are not probed. "Decoded" is any
// change of the result, not only of the family's output: the register-pressure prescan reads the register fields
// of every form (an unused Rc flipped from RZ to R254 moves the reserve), a field may only select between two paths
// that both ignore it, and in b1 a program that falls back to NoOp also records the token mode's refusal, so a bit
// that moves that refusal counts as decoded. Pure: never changes the lowering. isa_bits.cpp answers the converse
// question (which ignored bits are SET in the dump).
//
// Usage: sh tools/native-lowering-diff/bitprobe.sh <dump dir> [samples per opcode, default 30] [mode, default s1g1b1]
#include <atomic>
#include <set>
#include <thread>
#include "shader_recompiler/frontend/ampere/isa.h"
#include "probe_corpus.h"

namespace {
enum class Effect : u8 { Ignored, Refused, Decoded };

struct Sample {
    u32 opcode;
    size_t program;
    u32 index;
    std::array<Effect, 128> effect{};
};

bool Known(const Shader::Ampere::IsaRow* row, int bit) {
    return row && ((row->known[bit / 32] >> (bit % 32)) & 1U);
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <dump dir> [samples per opcode] [mode]\n", argv[0]);
        return 2;
    }
    const int per_opcode = argc > 2 ? std::atoi(argv[2]) : 30;
    const Probe::Mode mode = Probe::ParseModes(argc > 3 ? argv[3] : "s1g1b1").front();
    const auto programs = Probe::LoadCorpus(argv[1]);
    std::vector<Shader::Ampere::LoweredProgram> base(programs.size());
    std::vector<Sample> samples;
    std::map<u32, std::set<Probe::Encoding>> taken;
    size_t accepted = 0;
    for (size_t p = 0; p < programs.size(); ++p) {
        base[p] = Probe::Lower(programs[p].code, programs[p].address, mode);
        if (!base[p]) continue;
        ++accepted;
        for (u32 i = 0; i < base[p].source_size / 16; ++i) {
            const auto& inst = programs[p].code[i];
            auto& set = taken[inst.Bits(0, 12)];
            if (static_cast<int>(set.size()) >= per_opcode || !set.insert(Probe::Encoding(inst)).second) continue;
            samples.push_back({inst.Bits(0, 12), p, i});
        }
    }
    std::atomic<size_t> next{0};
    auto worker = [&] {
        for (size_t s; (s = next++) < samples.size();) {
            Sample& sample = samples[s];
            const auto& program = programs[sample.program];
            auto code = program.code;
            for (int bit = 12; bit < 105; ++bit) {
                code[sample.index].words[bit / 32] ^= 1U << (bit % 32);
                const auto result = Probe::Lower(code, program.address, mode);
                code[sample.index].words[bit / 32] ^= 1U << (bit % 32);
                sample.effect[bit] = !result                           ? Effect::Refused
                                     : Probe::Same(result, base[sample.program]) ? Effect::Ignored
                                                                                 : Effect::Decoded;
            }
        }
    };
    std::vector<std::thread> threads;
    for (unsigned t = 0; t < std::max(1U, std::thread::hardware_concurrency()); ++t) threads.emplace_back(worker);
    for (auto& t : threads) t.join();
    std::sort(samples.begin(), samples.end(), [](const Sample& a, const Sample& b) { return a.opcode < b.opcode; });

    std::printf("# bitprobe: mode %s, %zu distinct programs (%zu accepted), %zu samples, up to %d per opcode\n",
                mode.text.c_str(), programs.size(), accepted, samples.size(), per_opcode);
    std::printf("# inst <opcode> <program>@<offset> <words 0..2>_<word 3 bits 96..104> "
                "ignored: | refused: | decoded:\n");
    for (const auto& s : samples) {
        const auto& inst = programs[s.program].code[s.index];
        std::vector<int> by[3];
        for (int bit = 12; bit < 105; ++bit) by[static_cast<int>(s.effect[bit])].push_back(bit);
        std::printf("inst %03x %s@%x %08x_%08x_%08x_%03x ignored: %s | refused: %s | decoded: %s\n", s.opcode,
                    programs[s.program].name.c_str(), s.index * 16, inst.words[0], inst.words[1], inst.words[2],
                    inst.words[3] & 0x1ffU, Probe::Ranges(by[0]).c_str(), Probe::Ranges(by[1]).c_str(),
                    Probe::Ranges(by[2]).c_str());
    }
    std::printf("# opcode <op> <ISA row> n=<samples> always-ignored: | sometimes-ignored: | named-ignored (ISA knows, "
                "lowering ignores in some sample): | decoded-ISA-unknown (lowering decodes, ISA row does not know):\n");
    for (size_t a = 0; a < samples.size();) {
        size_t b = a;
        while (b < samples.size() && samples[b].opcode == samples[a].opcode) ++b;
        const u32 op = samples[a].opcode;
        const auto* row = Shader::Ampere::LookupRow(op);
        std::vector<int> always, sometimes, named, decoded_unknown;
        for (int bit = 12; bit < 105; ++bit) {
            size_t ignored = 0;
            bool decodes = false;
            for (size_t s = a; s < b; ++s) {
                const auto& inst = programs[samples[s].program].code[samples[s].index];
                ignored += samples[s].effect[bit] == Effect::Ignored;
                decodes |= samples[s].effect[bit] == Effect::Decoded ||
                           (samples[s].effect[bit] == Effect::Refused && Probe::BitSet(inst, bit));
            }
            if (ignored == b - a) always.push_back(bit);
            else if (ignored) sometimes.push_back(bit);
            if (ignored && Known(row, bit)) named.push_back(bit);
            if (decodes && !Known(row, bit)) decoded_unknown.push_back(bit);
        }
        std::printf("opcode %03x %s n=%zu always-ignored: %s | sometimes-ignored: %s | named-ignored: %s | "
                    "decoded-ISA-unknown: %s\n",
                    op, row ? row->name : "(no-row)", b - a, Probe::Ranges(always).c_str(),
                    Probe::Ranges(sometimes).c_str(), Probe::Ranges(named).c_str(),
                    Probe::Ranges(decoded_unknown).c_str());
        a = b;
    }
}

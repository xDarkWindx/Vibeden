// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Leak verifier of the native lowering (native-shader-gaps.md S16.20.2 guard 2, S16.28); an investigation tool, not a
// harness and not emulator code. Question: does a native register inside the lowering's own reserve (its scratch,
// saved predicates, uniform mirror) reach the lowered Maxwell words unprotected, the way the ISBEWR data register did
// (M15)? It answers without any list of the lowering's: neither the register operand declaration of the lowering
// (lowering/operands.h) nor the reference fork's table is the oracle. Only the Maxwell decode table of the test-only
// scratch collision checker (src/tests/video_core/native_lowering/scratch_collision.h, EffectOf) is used, to read
// which registers an output word names.
//
// Method, per mode and per distinct program of the dump (probe_corpus.h: content and base address): the program is
// lowered as LowerToMaxwell does in that mode, and its reserve taken from the pass that gave the result (the uniform
// floor retries and the NoOp fallback replayed, as scratch_collision.h LowerAndCheck does). For every instruction of
// an accepted program's lowered extent, deduplicated by encoding (bits 0..104) per mode, each candidate field (8 bits
// at 16, 24, 32, 40, 48, 56, 64, 72, 80 and 88; LEAK_FIELDS overrides) is replaced by two different registers A and B
// inside that reserve (the reserve's first register and the one two above it, or the next free pair when the native
// value is one of them), the whole program is lowered again with each, and the output words of that instruction are
// compared word by word:
//   refused     either substituted program is refused (the lowering saw the value; nothing to compare);
//   shadowed    the instruction's output starts with the register shadowing prefix (a bank-2 copy) in both;
//   moved       the substitution moved the program's reserve (a uniform field of the opcode): not compared;
//   unaligned   the two outputs differ in length: not compared word by word (counted); a leak still when a register
//               A + k is named only by the A output and B + k only by the B output (neither by the other nor by the
//               unsubstituted output), reported as "unaligned:<word>";
//   leak        a register a decoded output word reads or writes is A + k in one and B + k in the other at the same
//               word and operand position (0 <= k < 4): the native register reached the output as it was;
//   clean       otherwise.
// Words the decode table does not know are counted per native opcode (they are checked for nothing).
//
// Limits (also in the report): an immediate or offset field whose bits a known Maxwell word carries at a register
// position would read as a leak (none is expected: the table decodes immediate forms as immediates); a register that
// reaches an output word the table does not know is not seen; only the instructions of accepted programs and only the
// modes given; one field at a time; the programs given (the dump, or the unit tests' programs leak_tests.sh captures).
//
// Usage: leak_check <dir> [modes, default s1g0b1,s1g1b1]   (leak_check.sh builds it)
//   LEAK_FIELDS=16,24,32,64 restricts the fields; LEAK_SAMPLES=<n> caps the encodings per opcode (default: all);
//   LEAK_FORM_BITS=refuse lowers with native_form_bits=refuse (default warn, the emulator's: a form check refusal
//   would hide what a form reads from a field its form does not model).
#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include "tests/video_core/native_lowering/scratch_collision.h"
#include "probe_corpus.h"

namespace {
namespace Check = Shader::Ampere::LoweringCheck;
using Shader::Ampere::BarrierMode;
using Shader::Ampere::Instruction;
using Shader::Ampere::LoweredProgram;

enum class Verdict : u8 { Clean, Leak, Refused, Shadowed, Moved, Unaligned };
constexpr const char* VerdictNames[]{"clean", "leak", "refused", "shadowed", "moved", "unaligned"};

/// The form-bits mode of every lowering (LEAK_FORM_BITS=refuse|warn; default warn, the emulator's policy default):
/// in warn a form also reads the instructions its form check flags, which refuse would hide.
Shader::Ampere::FormBitsMode form_bits = Shader::Ampere::FormBitsMode::Warn;

std::vector<u32> Traps(const std::vector<Instruction>& code) {
    std::vector<u32> traps;
    for (u32 index = 0; index < code.size(); ++index)
        if (code[index].Bits(0, 12) == 0x95c) traps.push_back(index * sizeof(Instruction));
    return traps;
}

struct Lowered {
    LoweredProgram result;
    u32 reserve = 0;
};

/// LowerToMaxwell in `mode` (forced NoOp for bN), with the reserve of the pass that gave the result.
Lowered LowerWithReserve(const std::vector<Instruction>& code, u64 address, const Probe::Mode& mode) {
    const std::vector<u32> traps = Traps(code);
    u32 floor = Shader::Ampere::UniformBankBase;
    const auto pass = [&](BarrierMode barrier) {
        floor = Shader::Ampere::UniformBankBase;
        for (;;) {
            LoweredProgram result = Shader::Ampere::LowerToMaxwellPass(code, traps, mode.spills, mode.geometry, address,
                                                                       floor, barrier, form_bits);
            if (result.uniform_floor_needed >= floor) return result;
            floor = result.uniform_floor_needed;
        }
    };
    Lowered lowered;
    lowered.result = pass(mode.barrier == 'N' ? BarrierMode::NoOp : BarrierMode::Tokens);
    const std::string_view error = lowered.result.error;
    if (mode.barrier == '1' && !lowered.result &&
        (error == "native barrier cancellation exit path" || error == "native barrier cancellation mode" ||
         error == "native unclosed reconvergence scope"))
        lowered.result = pass(BarrierMode::NoOp);
    Shader::Ampere::Lowering::Program program{code, traps, mode.spills, mode.geometry, address, floor,
                                              lowered.result.barrier_mode};
    Shader::Ampere::Lowering::ScanRegisterReserve(program);
    lowered.reserve = program.reserved_register;
    return lowered;
}

std::span<const u64> Extent(const LoweredProgram& result, u32 index) {
    const auto& offsets = result.source_instruction_offsets;
    const size_t first = offsets[index];
    const size_t last = index + 1 < offsets.size() ? offsets[index + 1] : result.instructions.size();
    return std::span{result.instructions}.subspan(first, last - first);
}

bool Shadowed(std::span<const u64> words) {
    // PrepareRegisterPressure's prefix starts with NativeRegisterCopy(2, low, 0, low): a MOV into bank 2.
    return !words.empty() && Check::DecodeMaxwell(words.front()) == Check::MaxwellOpcode::MOV_reg &&
           ((words.front() >> 8) & 3) == 2;
}

struct Finding {
    Verdict verdict = Verdict::Clean;
    std::string detail; // leak: the output word, its Maxwell name, read/write and the offset k
};

struct Sample {
    u32 opcode;
    size_t program;
    u32 index;
    u32 reserve;
    std::vector<std::pair<u32, Finding>> fields; // field bit, finding
    std::set<std::string> unknown_words;
};

struct Pair {
    u32 a, b;
};

/// Two different registers inside [reserve, 254] other than `native` (the value already there), A two below B when
/// possible, so that a four-register operand at either still ends at or below R254 when the reserve allows it.
std::optional<Pair> Values(u32 reserve, u32 native) {
    std::vector<u32> free;
    for (u32 reg = reserve; reg <= 254; ++reg)
        if (reg != native) free.push_back(reg);
    if (free.size() < 2) return std::nullopt;
    return Pair{free[0], free.size() > 2 ? free[2] : free[1]};
}

/// Every register the decoded words read or write, with the Maxwell name of the first word that names it.
std::map<u32, std::string> NamedRegisters(std::span<const u64> words) {
    std::map<u32, std::string> named;
    for (const u64 word : words) {
        const Check::Effect effect = Check::EffectOf(word);
        for (const auto* list : {&effect.reads, &effect.writes})
            for (const u32 reg : *list) named.emplace(reg, Check::NameOf(Check::DecodeMaxwell(word)));
    }
    return named;
}

Finding Compare(std::span<const u64> wa, std::span<const u64> wb, std::span<const u64> base, Pair values,
                std::set<std::string>& unknown) {
    if (Shadowed(wa) && Shadowed(wb)) return {Verdict::Shadowed, {}};
    if (wa.size() != wb.size()) {
        // Outputs of different lengths cannot be compared word by word. A register A + k that only the A output names
        // (not the B output, not the unsubstituted one) while B + k is named only by the B output followed the
        // substitution somewhere in the sequence: a leak all the same.
        const auto na = NamedRegisters(wa), nb = NamedRegisters(wb), n0 = NamedRegisters(base);
        for (u32 k = 0; k < 4; ++k) {
            const auto a = na.find(values.a + k), b = nb.find(values.b + k);
            if (a != na.end() && b != nb.end() && !nb.contains(values.a + k) && !n0.contains(values.a + k) &&
                !na.contains(values.b + k) && !n0.contains(values.b + k))
                return {Verdict::Leak, "unaligned:" + a->second + "+" + std::to_string(k)};
        }
        return {Verdict::Unaligned, std::to_string(wa.size()) + "/" + std::to_string(wb.size())};
    }
    for (size_t k = 0; k < wa.size(); ++k) {
        const Check::Effect ea = Check::EffectOf(wa[k]), eb = Check::EffectOf(wb[k]);
        if (!ea.known || !eb.known) {
            unknown.insert(std::string(Check::NameOf(Check::DecodeMaxwell(ea.known ? wb[k] : wa[k]))));
            continue;
        }
        const auto follows = [&](const std::vector<u32>& ra, const std::vector<u32>& rb, const char* how) -> std::string {
            if (ra.size() != rb.size()) return {};
            for (size_t j = 0; j < ra.size(); ++j) {
                const s64 da = s64{ra[j]} - values.a, db = s64{rb[j]} - values.b;
                if (da == db && da >= 0 && da < 4)
                    return "w" + std::to_string(k) + ":" + std::string(Check::NameOf(Check::DecodeMaxwell(wa[k]))) +
                           ":" + how + "+" + std::to_string(da);
            }
            return {};
        };
        if (auto read = follows(ea.reads, eb.reads, "read"); !read.empty()) return {Verdict::Leak, read};
        if (auto write = follows(ea.writes, eb.writes, "write"); !write.empty()) return {Verdict::Leak, write};
    }
    return {Verdict::Clean, {}};
}

std::vector<u32> ParseFields() {
    std::vector<u32> fields;
    if (const char* env = std::getenv("LEAK_FIELDS")) {
        for (const char* at = env; *at;) {
            char* end{};
            fields.push_back(static_cast<u32>(std::strtoul(at, &end, 10)));
            at = *end ? end + 1 : end;
        }
        return fields;
    }
    for (u32 bit = 16; bit <= 88; bit += 8) fields.push_back(bit);
    return fields;
}

void Run(const std::vector<Probe::Program>& programs, const Probe::Mode& mode, const std::vector<u32>& fields,
         int per_opcode) {
    std::vector<Lowered> base(programs.size());
    std::vector<Sample> samples;
    std::map<u32, std::set<Probe::Encoding>> taken;
    size_t accepted = 0;
    for (size_t p = 0; p < programs.size(); ++p) {
        base[p] = LowerWithReserve(programs[p].code, programs[p].address, mode);
        if (!base[p].result) continue;
        ++accepted;
        for (u32 i = 0; i < base[p].result.source_size / 16; ++i) {
            const auto& inst = programs[p].code[i];
            auto& set = taken[inst.Bits(0, 12)];
            if ((per_opcode > 0 && static_cast<int>(set.size()) >= per_opcode) ||
                !set.insert(Probe::Encoding(inst)).second)
                continue;
            samples.push_back({inst.Bits(0, 12), p, i, base[p].reserve, {}, {}});
        }
    }
    std::atomic<size_t> next{0};
    auto worker = [&] {
        for (size_t s; (s = next++) < samples.size();) {
            Sample& sample = samples[s];
            const auto& program = programs[sample.program];
            for (const u32 bit : fields) {
                const Instruction& original = program.code[sample.index];
                const auto values = Values(sample.reserve, original.Bits(bit, 8));
                if (!values) continue;
                auto code = program.code;
                const auto substitute = [&](u32 value) {
                    auto& word = code[sample.index].words[bit / 32];
                    word = (word & ~(0xffU << (bit % 32))) | (value << (bit % 32));
                    return LowerWithReserve(code, program.address, mode);
                };
                const Lowered la = substitute(values->a);
                const Lowered lb = substitute(values->b);
                Finding finding;
                if (!la.result || !lb.result) finding = {Verdict::Refused, {}};
                else if (la.reserve != sample.reserve || lb.reserve != sample.reserve) finding = {Verdict::Moved, {}};
                else if (la.result.source_instruction_offsets.size() <= sample.index ||
                         lb.result.source_instruction_offsets.size() <= sample.index)
                    finding = {Verdict::Unaligned, "extent"};
                else
                    finding = Compare(Extent(la.result, sample.index), Extent(lb.result, sample.index),
                                      Extent(base[sample.program].result, sample.index), *values, sample.unknown_words);
                sample.fields.emplace_back(bit, std::move(finding));
            }
        }
    };
    std::vector<std::thread> threads;
    for (unsigned t = 0; t < std::max(1U, std::thread::hardware_concurrency()); ++t) threads.emplace_back(worker);
    for (auto& t : threads) t.join();
    std::sort(samples.begin(), samples.end(), [](const Sample& a, const Sample& b) {
        return std::tie(a.opcode, a.program, a.index) < std::tie(b.opcode, b.program, b.index);
    });

    std::printf("######## mode %s, native_form_bits=%s: %zu distinct programs (%zu accepted), %zu distinct encodings probed, fields",
                mode.text.c_str(), form_bits == Shader::Ampere::FormBitsMode::Warn ? "warn" : "refuse", programs.size(),
                accepted, samples.size());
    for (const u32 bit : fields) std::printf(" %u", bit);
    std::printf("\n");
    // Per native opcode: encodings, leaks (by field), verdict counts, unknown words; then every leak.
    struct Totals {
        size_t encodings = 0;
        std::array<size_t, 6> verdicts{};
        std::map<u32, size_t> leak_fields;
        std::set<std::string> leak_programs, unknown;
        std::vector<std::string> examples;
        size_t leak_instructions = 0;
    };
    std::map<u32, Totals> by_opcode;
    for (const Sample& sample : samples) {
        Totals& t = by_opcode[sample.opcode];
        ++t.encodings;
        t.unknown.insert(sample.unknown_words.begin(), sample.unknown_words.end());
        bool leaked = false;
        for (const auto& [bit, finding] : sample.fields) {
            ++t.verdicts[static_cast<size_t>(finding.verdict)];
            if (finding.verdict != Verdict::Leak) continue;
            leaked = true;
            ++t.leak_fields[bit];
            const auto& inst = programs[sample.program].code[sample.index];
            char line[512];
            std::snprintf(line, sizeof(line), "leak %03x field %u %s@%x [%08x %08x %08x] reserve R%u %s", sample.opcode,
                          bit, programs[sample.program].name.c_str(), sample.index * 16, inst.words[0], inst.words[1],
                          inst.words[2], sample.reserve, finding.detail.c_str());
            std::printf("%s\n", line);
            if (t.examples.size() < 2) t.examples.push_back(line + 5);
        }
        if (leaked) {
            ++t.leak_instructions;
            t.leak_programs.insert(programs[sample.program].name);
        }
    }
    size_t leak_opcodes = 0, leak_encodings = 0;
    std::printf("# opcode <op> encodings <n> | leak <encodings> in <programs> programs, fields <bit:count> | clean "
                "refused shadowed moved unaligned | unknown output words\n");
    for (const auto& [opcode, t] : by_opcode) {
        std::string fields_text;
        for (const auto& [bit, count] : t.leak_fields)
            fields_text += (fields_text.empty() ? "" : ",") + std::to_string(bit) + ":" + std::to_string(count);
        std::string unknown;
        for (const auto& name : t.unknown) unknown += (unknown.empty() ? "" : ",") + name;
        std::printf("opcode %03x encodings %zu | leak %zu in %zu programs, fields %s | %zu %zu %zu %zu %zu | %s\n",
                    opcode, t.encodings, t.leak_instructions, t.leak_programs.size(),
                    fields_text.empty() ? "-" : fields_text.c_str(), t.verdicts[0], t.verdicts[2], t.verdicts[3],
                    t.verdicts[4], t.verdicts[5], unknown.empty() ? "-" : unknown.c_str());
        if (t.leak_instructions) {
            ++leak_opcodes;
            leak_encodings += t.leak_instructions;
            for (const auto& example : t.examples) std::printf("    e.g. %s\n", example.c_str());
        }
    }
    std::printf("== mode %s: leaks in %zu encodings of %zu opcodes\n", mode.text.c_str(), leak_encodings, leak_opcodes);
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <dump dir> [modes]\n", argv[0]);
        return 2;
    }
    const auto modes = Probe::ParseModes(argc > 2 ? argv[2] : "s1g0b1,s1g1b1");
    if (const char* mode = std::getenv("LEAK_FORM_BITS"); mode && std::string_view{mode} == "refuse")
        form_bits = Shader::Ampere::FormBitsMode::Refuse;
    const int per_opcode = std::getenv("LEAK_SAMPLES") ? std::atoi(std::getenv("LEAK_SAMPLES")) : 0;
    const auto fields = ParseFields();
    const auto programs = Probe::LoadCorpus(argv[1]);
    if (programs.empty()) {
        std::fprintf(stderr, "no native programs in %s\n", argv[1]);
        return 2;
    }
    for (const auto& mode : modes) Run(programs, mode, fields, per_opcode);
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The native instructions of a dump against the ISA table and against the lowering (native-shader-gaps.md S16.9 M4
// to M6, S16.12). Three measurements, over distinct programs (probe_corpus.h), each with counts per title:
//   (a) no-row: opcodes (bits 0..11) the ISA table (ampere_isa_table.h, Mesa NAK's SM70 field map) has no row for;
//   (b) unknown: per opcode with a row, the instructions with a bit set the row does not explain (FirstUnknownBit in
//       isa.h), with the histogram of every such bit;
//   (c) set-ignored: per distinct encoding (bits 0..104) of the accepted programs, every bit 12..104 that is SET and
//       whose clearing leaves the complete lowered result equal in some given mode: a 1 the lowering reads as a 0. It
//       is the converse of bitprobe.cpp (which flips every bit of a sample) and exhaustive over the dump: an ignored
//       bit never set here can be refused with no effect on this dump; one set here is a field the lowering drops,
//       either a modifier it mis-lowers or a don't-care that must be named.
// (a) and (b) are printed twice: over every instruction of every program file ("all": the dump may hold words past the
// program's end; all-zero words are skipped as padding) and over the lowered extent (source_size) of the programs the
// lowering accepts in the first mode ("accepted").
//
// Limits: (c) tests each encoding in the first program that holds it, and counts its other instances with that result
// (an encoding whose lowering depends on the program, e.g. a barrier in a program that falls back to the NoOp mode,
// can differ elsewhere); one bit at a time; only the modes given; scheduling bits 105..127 are not tested. Pure: never
// changes the lowering.
//
// Usage: sh tools/native-lowering-diff/isa_bits.sh <dump dir> [modes, default s1g1b1,s1g1bN]
#include <atomic>
#include <set>
#include <thread>
#include "shader_recompiler/frontend/ampere/isa.h"
#include "probe_corpus.h"

namespace {
using Shader::Ampere::Instruction;

struct Where {
    size_t program;
    u32 index;
};

// Instance counts per title, and the programs that hold them.
struct Tally {
    size_t instances = 0;
    std::map<std::string, size_t> per_title;
    std::set<size_t> programs;
    void Add(const Probe::Program& program, size_t p) {
        ++instances;
        ++per_title[program.title];
        programs.insert(p);
    }
    std::string Titles() const {
        std::string out;
        for (const auto& [title, n] : per_title) out += (out.empty() ? "" : " ") + title + ":" + std::to_string(n);
        return out;
    }
};

bool Known(const Shader::Ampere::IsaRow* row, int bit) {
    return row && ((row->known[bit / 32] >> (bit % 32)) & 1U);
}

bool Zero(const Instruction& inst) {
    return (inst.words[0] | inst.words[1] | inst.words[2] | inst.words[3]) == 0;
}

void RowReport(const char* scope, const std::vector<Probe::Program>& programs, const std::vector<u32>& extent) {
    std::map<u32, Tally> no_row, total;
    std::map<u32, Tally> unknown;
    std::map<u32, std::map<int, size_t>> histogram;
    for (size_t p = 0; p < programs.size(); ++p) {
        for (u32 i = 0; i < extent[p]; ++i) {
            const auto& inst = programs[p].code[i];
            if (Zero(inst)) continue;
            const u32 op = inst.Bits(0, 12);
            total[op].Add(programs[p], p);
            const auto* row = Shader::Ampere::LookupRow(op);
            if (!row) {
                no_row[op].Add(programs[p], p);
                continue;
            }
            if (Shader::Ampere::FirstUnknownBit(inst, *row) < 0) continue;
            unknown[op].Add(programs[p], p);
            for (int bit = 0; bit < 128; ++bit)
                if (Probe::BitSet(inst, bit) && !Known(row, bit)) ++histogram[op][bit];
        }
    }
    size_t instructions = 0;
    for (const auto& [op, t] : total) instructions += t.instances;
    std::printf("\n## %s: %zu instructions, %zu opcodes\n", scope, instructions, total.size());
    std::printf("# (a) no-row <op> instances=<n> programs=<n> per title\n");
    for (const auto& [op, t] : no_row)
        std::printf("no-row %s %03x instances=%zu programs=%zu %s\n", scope, op, t.instances, t.programs.size(),
                    t.Titles().c_str());
    std::printf("# (b) unknown <op> <row> instances=<with an unknown bit>/<all> programs=<n> per title | bit:count\n");
    for (const auto& [op, t] : unknown) {
        std::string bits;
        for (const auto& [bit, n] : histogram[op]) bits += ' ' + std::to_string(bit) + ':' + std::to_string(n);
        std::printf("unknown %s %03x %s instances=%zu/%zu programs=%zu %s |%s\n", scope, op,
                    Shader::Ampere::LookupRow(op)->name, t.instances, total[op].instances, t.programs.size(),
                    t.Titles().c_str(), bits.c_str());
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <dump dir> [modes]\n", argv[0]);
        return 2;
    }
    const auto modes = Probe::ParseModes(argc > 2 ? argv[2] : "s1g1b1,s1g1bN");
    const auto programs = Probe::LoadCorpus(argv[1]);
    size_t files = 0;
    for (const auto& program : programs) files += program.copies;

    // Base results, and the lowered extent of the programs the first mode accepts.
    using Results = std::vector<Shader::Ampere::LoweredProgram>;
    std::vector<Results> base(modes.size(), Results(programs.size()));
    std::vector<u32> whole(programs.size()), accepted(programs.size());
    for (size_t p = 0; p < programs.size(); ++p) {
        whole[p] = static_cast<u32>(programs[p].code.size());
        for (size_t m = 0; m < modes.size(); ++m)
            base[m][p] = Probe::Lower(programs[p].code, programs[p].address, modes[m]);
        accepted[p] = base[0][p] ? base[0][p].source_size / 16 : 0;
    }
    const auto lowered = std::count_if(accepted.begin(), accepted.end(), [](u32 n) { return n != 0; });
    std::printf("# isa_bits: %zu files, %zu distinct programs (content and base address), %zu accepted in %s\n", files,
                programs.size(), static_cast<size_t>(lowered), modes[0].text.c_str());
    RowReport("all", programs, whole);
    RowReport("accepted", programs, accepted);

    // (c) every distinct encoding of the accepted extent, first holder tested.
    std::map<Probe::Encoding, std::vector<Where>> encodings;
    for (size_t p = 0; p < programs.size(); ++p)
        for (u32 i = 0; i < accepted[p]; ++i) encodings[Probe::Encoding(programs[p].code[i])].push_back({p, i});
    struct Job {
        const std::vector<Where>* where;
        std::vector<std::pair<int, std::string>> ignored; // set bit, modes in which clearing it changes nothing
    };
    std::vector<Job> jobs;
    for (const auto& [encoding, where] : encodings) jobs.push_back({&where, {}});
    std::atomic<size_t> next{0};
    auto worker = [&] {
        for (size_t j; (j = next++) < jobs.size();) {
            const Where first = jobs[j].where->front();
            const auto& program = programs[first.program];
            auto code = program.code;
            for (int bit = 12; bit < 105; ++bit) {
                if (!Probe::BitSet(code[first.index], bit)) continue;
                std::string in;
                code[first.index].words[bit / 32] ^= 1U << (bit % 32);
                for (size_t m = 0; m < modes.size(); ++m) {
                    if (!base[m][first.program]) continue;
                    if (!Probe::Same(Probe::Lower(code, program.address, modes[m]), base[m][first.program])) continue;
                    // The barrier mode the program's result came from (b1 falls back to NoOp per program).
                    const bool noop = base[m][first.program].barrier_mode == Shader::Ampere::BarrierMode::NoOp;
                    in += (in.empty() ? "" : ",") + modes[m].text + (noop ? "/noop" : "/tok");
                }
                code[first.index].words[bit / 32] ^= 1U << (bit % 32);
                if (!in.empty()) jobs[j].ignored.emplace_back(bit, in);
            }
        }
    };
    std::vector<std::thread> threads;
    for (unsigned t = 0; t < std::max(1U, std::thread::hardware_concurrency()); ++t) threads.emplace_back(worker);
    for (auto& t : threads) t.join();

    std::map<u32, Tally> all_instances, flagged;
    std::map<u32, std::map<std::pair<int, std::string>, Tally>> per_bit;
    std::map<u32, std::vector<std::string>> examples;
    for (const auto& job : jobs) {
        const Where first = job.where->front();
        const auto& inst = programs[first.program].code[first.index];
        const u32 op = inst.Bits(0, 12);
        for (const Where& w : *job.where) {
            all_instances[op].Add(programs[w.program], w.program);
            if (!job.ignored.empty()) flagged[op].Add(programs[w.program], w.program);
            for (const auto& key : job.ignored) per_bit[op][key].Add(programs[w.program], w.program);
        }
        if (job.ignored.empty()) continue;
        std::string bits;
        for (const auto& [bit, in] : job.ignored) bits += ' ' + std::to_string(bit);
        char line[256];
        std::snprintf(line, sizeof line, "%s@%x %08x_%08x_%08x_%03x x%zu set-ignored:%s",
                      programs[first.program].name.c_str(), first.index * 16, inst.words[0], inst.words[1],
                      inst.words[2], inst.words[3] & 0x1ffU, job.where->size(), bits.c_str());
        examples[op].emplace_back(line);
    }
    std::printf("\n## (c) set-ignored: %zu distinct encodings in the accepted extent, modes", jobs.size());
    for (const auto& m : modes) std::printf(" %s", m.text.c_str());
    std::printf("\n# set-ignored <op> <row> instances=<with a set ignored bit>/<all> programs=<n> per title\n"
                "#   bit <b> <K: ISA row names it | U: row does not know it> <modes in which it is ignored, /tok or\n"
                "#     /noop: the barrier mode of the program's result there> instances=<n> programs=<n> per title\n"
                "#   enc <first program>@<offset> <encoding> x<instances> set-ignored: <bits>\n");
    for (const auto& [op, t] : flagged) {
        const auto* row = Shader::Ampere::LookupRow(op);
        std::printf("set-ignored %03x %s instances=%zu/%zu programs=%zu %s\n", op, row ? row->name : "(no-row)",
                    t.instances, all_instances[op].instances, t.programs.size(), t.Titles().c_str());
        for (const auto& [key, bt] : per_bit[op])
            std::printf("  bit %d %c %s instances=%zu programs=%zu %s\n", key.first, Known(row, key.first) ? 'K' : 'U',
                        key.second.c_str(), bt.instances, bt.programs.size(), bt.Titles().c_str());
        for (const auto& line : examples[op]) std::printf("  enc %s\n", line.c_str());
    }
}

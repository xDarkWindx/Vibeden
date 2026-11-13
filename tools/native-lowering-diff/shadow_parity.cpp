// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Shadow parity pass (docs/native-shader-gaps.md S16.20.2 guard 3, S16.22): for every native instruction of every program
// of a dump, what our lowering did with a register operand inside its own reserve, against what the reference fork's
// operand table says those operands are. Not emulator code and not a harness: an observation of the dump archive.
//
// Our side is observed on the real LowerToMaxwell result, not re-derived from our lists:
//   - the outcome: the program accepted or refused (offset and message), in the emulator's mode (register spills on,
//     not geometry, no verified traps, barrier_noop_fallback as given);
//   - shadowed: the output range of the instruction (source_instruction_offsets) starts with the copy prefix of
//     PrepareRegisterPressure (NativeRegisterCopy into bank 2), the only producer of that word;
//   - the reserve boundary the lowering used: the result does not expose it, so the program is lowered again by the
//     real LowerToMaxwellPass, with the final uniform floor and barrier mode of the first run, behind one probe
//     instruction (opcode 0xfff, in no scan list and with no case anywhere) whose bits 16-23 name Rk: the pass refuses it
//     with "native register shadowing mode" when Rk is in the reserve and with "unsupported native opcode" otherwise,
//     both at offset 0; a binary search over k gives the boundary. A probe that answers anything else is counted.
// The oracle is the reference's operand table (pressure_probe.h on its PrepareRegisterPressure, shadow_parity_ref.cpp)
// and its requires_shadow field rule, applied with OUR boundary (the two lowerings reserve differently).
//
// Output, one line each: "P <file> <OK|REJ> <boundary> <floor> <mode> <checks>" per program and
// "E <bucket> <opcode> <file> <offset> <detail>" per finding; shadow_parity.py groups them. Buckets (S16.22):
//   a      accepted, not shadowed, an operand of the reference's table (that its loop checks) starts in the reserve;
//   a2     shadowed, but such an operand is not declared in OUR table (so our rewrite leaves it; derived from our table);
//   b-ref  accepted, not shadowed, an operand starts below the reserve and runs into it, by the reference's spans;
//   b-ours the same by our table's spans, where our table has the opcode;
//   c      refused here with operands in the reserve that the reference's table would shadow (all of them declared,
//          none crossing the boundary);
//   d      accepted, neither table has a case, and a candidate field (16, 24, 32, 64) holds a value in the reserve: a
//          register cannot be told from an immediate here;
//   shadowed  every instruction shadowed here, with the reference's operands in the reserve (the context of a2 and e);
//   e      shadowed here, and the reference would not shadow (e-none: no field its loop checks is in the reserve;
//          e-refuse: its table refuses).
// Limits: the oracle is a hand-written table too; the dump has no Fire Emblem or Pokopia native program (M11);
// instructions of refused programs other than the refused one are not observable (the result is cleared).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"
#include "corpus.h"
#include "pressure_probe.h"

namespace ShadowParity {
Table RefTable(const Words& words);
bool RefLoopChecks(const Words& w, std::uint32_t bit);
}

namespace {
using namespace ShadowParity;
using Shader::Ampere::Instruction;
using Shader::Ampere::LoweredProgram;

Table OurTable(const Words& words) {
    return ProbeTable(words, [](const Words& w, std::uint32_t reserved) -> std::optional<Words> {
        Instruction insn{};
        insn.words = w;
        const auto r = Shader::Ampere::PrepareRegisterPressure(insn, reserved);
        if (!r.valid) return std::nullopt;
        return r.instruction.words;
    });
}

template <Table (*Probe)(const Words&)>
const Table& Cached(const Words& w) {
    static std::map<Words, Table> cache;
    const Words key = TableKey(w);
    auto it = cache.find(key);
    if (it == cache.end()) it = cache.emplace(key, Probe(key)).first;
    return it->second;
}

bool IsShadowPrefix(std::uint64_t w) {
    const std::uint64_t fixed = 0x5c98000000070000ULL | (std::uint64_t{10} << 44);
    const std::uint64_t mask = ~(0xffULL | (0xfULL << 8) | (0xffULL << 20));
    return (w & mask) == fixed && ((w >> 8) & 0xf) == 2 && (w & 0xff) == ((w >> 20) & 0xff);
}

/// The operands of table t that start in the reserve (crossing false; with gate, only the fields the reference's loop
/// checks) or that start below it and run into it (crossing true), as "b<bit>=R<reg>x<count>".
std::string Fields(const Words& w, const Table& t, std::uint32_t boundary, bool crossing, bool gate = false) {
    std::string s;
    for (int i = 0; i < t.n; ++i) {
        const auto [bit, count] = t.operands[i];
        const std::uint32_t reg = Field(w, bit);
        if (reg == 255) continue;
        const bool hit = crossing ? (reg < boundary && reg + count > boundary) : reg >= boundary;
        if (!hit || (gate && !crossing && !RefLoopChecks(w, bit))) continue;
        s += (s.empty() ? "" : ",") + std::string("b") + std::to_string(bit) + "=R" + std::to_string(reg) + "x" +
             std::to_string(count);
    }
    return s;
}

struct Observed {
    LoweredProgram result;
    std::uint32_t floor = 216;
    bool replay_matches = false;
};

Observed Lower(std::span<const Instruction> code, bool fallback) {
    Observed o;
    o.result = Shader::Ampere::LowerToMaxwell(code, {}, true, false, 0, fallback);
    // The same loop as LowerToMaxwell's, in the mode its result came from, to learn the final uniform floor.
    LoweredProgram last;
    for (;;) {
        last = Shader::Ampere::LowerToMaxwellPass(code, {}, true, false, 0, o.floor, o.result.barrier_mode);
        if (last.uniform_floor_needed >= o.floor) break;
        o.floor = last.uniform_floor_needed;
    }
    o.replay_matches = last.instructions == o.result.instructions && last.error == o.result.error &&
                       last.error_offset == o.result.error_offset;
    return o;
}

/// The boundary, or ~0 when a probe answers something else than the two expected refusals at offset 0.
std::uint32_t Boundary(std::span<const Instruction> code, const Observed& o) {
    std::vector<Instruction> probe(code.size() + 1);
    std::copy(code.begin(), code.end(), probe.begin() + 1);
    const auto in_reserve = [&](std::uint32_t k) -> int {
        probe[0].words = {0xfffU | (k << 16), 0, 0, 0};
        const auto r = Shader::Ampere::LowerToMaxwellPass(probe, {}, true, false, 0, o.floor, o.result.barrier_mode);
        if (r.error_offset != 0) return -1;
        if (r.error == "native register shadowing mode") return 1;
        if (r.error == "unsupported native opcode") return 0;
        return -1;
    };
    if (in_reserve(254) != 1 || in_reserve(0) != 0) return ~0U;
    std::uint32_t lo = 0, hi = 254; // in_reserve(lo) == 0, in_reserve(hi) == 1
    while (hi - lo > 1) {
        const std::uint32_t mid = (lo + hi) / 2;
        const int r = in_reserve(mid);
        if (r < 0) return ~0U;
        (r ? hi : lo) = mid;
    }
    return hi;
}

void Emit(const char* bucket, std::uint32_t opcode, const std::string& file, std::uint32_t index, const std::string& d) {
    std::printf("E %s %03x %s %x %s\n", bucket, opcode, file.c_str(), index * 16, d.empty() ? "-" : d.c_str());
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: shadow_parity <dump dir> (SHADOW_PARITY_FALLBACK=0 turns barrier_noop_fallback off)\n");
        return 2;
    }
    const char* env = std::getenv("SHADOW_PARITY_FALLBACK");
    const bool fallback = !(env && std::string_view(env) == "0");
    ForEachNativeProgram<Instruction>(argv[1], false, [&](const std::string& name, const auto& code) {
        const Observed o = Lower(code, fallback);
        const std::uint32_t boundary = Boundary(code, o);
        const auto& r = o.result;
        std::uint32_t prefix_outside_start = 0, shadowed_count = 0;
        if (boundary != ~0U && r) {
            const auto& off = r.source_instruction_offsets;
            for (std::uint32_t i = 0; i < off.size(); ++i) {
                const std::uint32_t begin = off[i];
                const std::uint32_t end = i + 1 < off.size() ? off[i + 1] : static_cast<std::uint32_t>(r.instructions.size());
                const bool shadowed = begin < end && IsShadowPrefix(r.instructions[begin]);
                shadowed_count += shadowed;
                for (std::uint32_t k = begin + 1; !shadowed && k < end; ++k)
                    prefix_outside_start += IsShadowPrefix(r.instructions[k]);
                const Words w = code[i].words;
                const std::uint32_t opcode = w[0] & 0xfff;
                const Table& ref = Cached<RefTable>(w);
                const Table& ours = Cached<OurTable>(w);
                const std::string ref_in = Fields(w, ref, boundary, false, true);
                if (!shadowed) {
                    if (!ref_in.empty()) Emit("a", opcode, name, i, ref_in);
                    const std::string ref_cross = Fields(w, ref, boundary, true);
                    if (!ref_cross.empty()) Emit("b-ref", opcode, name, i, ref_cross);
                    const std::string our_cross = ours.has_case ? Fields(w, ours, boundary, true) : std::string{};
                    if (!our_cross.empty()) Emit("b-ours", opcode, name, i, our_cross);
                    if (!ref.has_case && !ours.has_case) {
                        std::string d;
                        for (auto bit : kFields) {
                            const std::uint32_t v = Field(w, bit);
                            if (v >= boundary && v < 255)
                                d += (d.empty() ? "" : ",") + std::string("b") + std::to_string(bit) + "=" + std::to_string(v);
                        }
                        if (!d.empty()) Emit("d", opcode, name, i, d);
                    }
                    continue;
                }
                Emit("shadowed", opcode, name, i, ref_in);
                // Shadowed here. a2: an operand the reference declares (and checks) in the reserve that our table lacks.
                std::string missing;
                for (int k = 0; k < ref.n; ++k) {
                    const auto [bit, count] = ref.operands[k];
                    const std::uint32_t reg = Field(w, bit);
                    if (reg == 255 || reg < boundary || !RefLoopChecks(w, bit)) continue;
                    bool declared = false;
                    for (int j = 0; j < ours.n; ++j) declared |= ours.operands[j].bit == bit;
                    if (!declared) missing += (missing.empty() ? "" : ",") + std::string("b") + std::to_string(bit) + "=R" + std::to_string(reg);
                }
                if (!missing.empty()) Emit("a2", opcode, name, i, missing);
                // e: would the reference shadow it? Its loop needs a checked field in the reserve; its table then needs a
                // case that declares every such field, with no declared span crossing the boundary.
                bool triggered = false, covered = ref.has_case;
                for (auto bit : kFields) {
                    const std::uint32_t reg = Field(w, bit);
                    if (reg < boundary || reg == 255 || !RefLoopChecks(w, bit)) continue;
                    triggered = true;
                    bool declared = false;
                    for (int j = 0; j < ref.n; ++j) declared |= ref.operands[j].bit == bit;
                    covered &= declared;
                }
                if (!Fields(w, ref, boundary, true).empty()) covered = false;
                if (!triggered) Emit("e-none", opcode, name, i, "-");
                else if (!covered) Emit("e-refuse", opcode, name, i, ref_in);
            }
        } else if (boundary != ~0U && r.error_offset / 16 < code.size()) {
            const std::uint32_t i = r.error_offset / 16;
            const Words w = code[i].words;
            const Table& ref = Cached<RefTable>(w);
            bool triggered = false, covered = ref.has_case;
            for (auto bit : kFields) {
                const std::uint32_t reg = Field(w, bit);
                if (reg < boundary || reg == 255 || !RefLoopChecks(w, bit)) continue;
                triggered = true;
                bool declared = false;
                for (int j = 0; j < ref.n; ++j) declared |= ref.operands[j].bit == bit;
                covered &= declared;
            }
            if (!Fields(w, ref, boundary, true).empty()) covered = false;
            if (triggered && covered) {
                std::string why(r.error);
                std::replace(why.begin(), why.end(), ' ', '_');
                Emit("c", w[0] & 0xfff, name, i, Fields(w, ref, boundary, false, true) + ";" + why);
            }
        }
        std::printf("P %s %s %u %u %s replay=%s probe=%s prefix_outside_start=%u shadowed=%u\n", name.c_str(), r ? "OK" : "REJ",
                    boundary, o.floor, r.barrier_mode == Shader::Ampere::BarrierMode::NoOp ? "noop" : "tokens",
                    o.replay_matches ? "same" : "DIFFERENT", boundary == ~0U ? "FAILED" : "ok", prefix_outside_start,
                    shadowed_count);
    });
}

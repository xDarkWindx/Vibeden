// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "video_core/macro_turing.h"

// What a native (Turing) macro call can do on any path through its code: the methods it can write, whether each is a
// constant of the code, whether it uses the data RAM, and the data RAM words and registers it can read. Pure: a function
// of the decoded code and the start, no engine. The eligibility of a call to run whole on the split's back
// (FrontRunOnBack) is a function of it and of a back-writable predicate the engine gives (Classify).
//
// Own port of TuringMacroInterpreter::AnalyzeEffects, repository xDarkWindx/xLichx, commit 9c9a1dfa,
// src/video_core/macro_turing.h. The abstract interpretation is the same: constant propagation of the 24 registers,
// the carry, the method and its increment, joined to "unknown" where paths meet; every branch either way, every loop
// any number of times; FIFO loads and register/data RAM reads unknown. What differs:
//  - It reads OUR decoded form (TuringMacroInterpreter::Instruction: predicate_masks[1] for a non-zero predicate
//    register, [0] for zero; load_mask), as MacroEngine keeps it in native_decoded_code.
//  - States sit in a flat slot table per (instruction, END before it) instead of a hash map, and each instruction is
//    decoded already.
//  - A cap on the work items: hit, the answer is the conservative one (methods not known, data RAM used, reads not
//    known, `complete` false). The fixpoint is bounded without it (each state's 27 values only go known -> unknown);
//    the cap bounds the time of a pathological code anyway.
//  - The emitted 0x154/0x155/0x158 are in `methods` although our interpreter consumes them itself (the FIFO DMA
//    read), so a caller can tell a memory-reading macro; 0x156/0x157/0x159/0x15a fail our interpreter and are in
//    `methods` too.
// Soundness (everything a real run of TuringMacroInterpreter emits is in `methods` when `methods_known`): the
// differential case of src/tests/video_core/macro_effects.cpp runs random macros on the real interpreter against it.
namespace Tegra::MacroEffects {

using Word = TuringMacroInterpreter::Word;
using Instruction = TuringMacroInterpreter::Instruction;

inline constexpr Word MmeDmaRead = 0x157;       ///< MME_DMA_READ: words land in the data RAM (fails our interpreter)
inline constexpr Word MmeDmaReadFifoed = 0x158; ///< MME_DMA_READ_FIFOED: words land in the parameter FIFO
inline constexpr std::size_t DefaultWorkCap = std::size_t{1} << 20;

struct Effects {
    std::vector<Word> methods; ///< Ascending, each once: the methods a call can emit (all of them if methods_known)
    bool methods_known{true};  ///< False: some emit's method is computed from values the code does not fix
    bool data_ram{};           ///< DREAD or DWRITE can run
    std::vector<Word> data_ram_reads; ///< Ascending, each once; all of them only if data_ram_reads_known
    bool data_ram_reads_known{true};
    std::vector<Word> register_reads; ///< MME_READ addresses (& 0xffff), ascending; all only if register_reads_known
    bool register_reads_known{true};
    bool complete{true}; ///< False: the work cap was hit and the fields above are the conservative answer
};

namespace Detail {

struct Value {
    bool known;
    Word value;
    bool operator==(const Value&) const = default;
};
inline constexpr Value Unknown{false, 0};
[[nodiscard]] constexpr Value Known(Word value) {
    return Value{true, value};
}

struct State {
    std::array<Value, 24> regs;
    Value carry, method, increment;
    bool operator==(const State&) const = default;
};

/// Where a lane sends the call: on (Next), to `pc` (Jump: no END cancel; Branch: may cancel the END), or nowhere.
struct Flow {
    enum Kind : std::uint8_t { Next, Jump, Branch, Stop } kind{Next};
    Word pc{};
    bool cancel_end{};
};

inline void SortUnique(std::vector<Word>& list) {
    std::ranges::sort(list);
    list.erase(std::unique(list.begin(), list.end()), list.end());
}

} // namespace Detail

[[nodiscard]] inline Effects Analyze(std::span<const Instruction> code, Word start,
                                     std::size_t work_cap = DefaultWorkCap) {
    using namespace Detail;
    const Word count = static_cast<Word>(code.size());
    Effects effects;
    // Slot of each (pc, an END before it makes it the call's last) = pc * 2 + last; -1: not reached.
    std::vector<std::int32_t> slot(std::size_t{count} * 2, -1);
    std::vector<State> states;
    std::vector<Word> work;
    // By a loop's last instruction: where its loops start over (any LOOP instruction that ends there).
    std::vector<std::pair<Word, Word>> loops; // (end, start)
    const auto reach = [&](Word pc, bool last, const State& state) {
        if (pc >= count) {
            return; // the call fails there: no instruction runs
        }
        const Word index = pc * 2 + (last ? 1U : 0U);
        if (slot[index] < 0) {
            slot[index] = static_cast<std::int32_t>(states.size());
            states.push_back(state);
        } else {
            State& old = states[static_cast<std::size_t>(slot[index])];
            State joined = old;
            const auto join = [](Value& to, const Value& from) {
                if (to != from) {
                    to = Unknown;
                }
            };
            for (std::size_t i = 0; i < joined.regs.size(); ++i) {
                join(joined.regs[i], state.regs[i]);
            }
            join(joined.carry, state.carry);
            join(joined.method, state.method);
            join(joined.increment, state.increment);
            if (joined == old) {
                return;
            }
            old = joined;
        }
        work.push_back(index);
    };
    State entry;
    entry.regs.fill(Unknown); // reading one before writing it fails the call
    entry.carry = entry.method = entry.increment = Known(0);
    reach(start, false, entry);
    std::size_t done = 0;
    while (!work.empty()) {
        if (++done > work_cap) {
            effects.methods_known = false;
            effects.data_ram = true;
            effects.data_ram_reads_known = false;
            effects.register_reads_known = false;
            effects.complete = false;
            break;
        }
        const Word index = work.back();
        work.pop_back();
        const Word pc = index / 2;
        const bool last = (index & 1) != 0;
        const State before = states[static_cast<std::size_t>(slot[index])];
        const Instruction& d = code[pc];
        const auto get = [&d](const State& state, Word reg, Word lane) -> Value {
            if (reg < 24) {
                return state.regs[reg];
            }
            switch (reg) {
            case 24: return Known(0);
            case 25: return Known(Word(std::int32_t(std::int16_t(d.imm[lane]))));
            case 26: return Known(Word(std::int32_t(std::int16_t(d.imm[1 - lane]))));
            case 27: return Known((d.imm[0] << 16) | d.imm[1]);
            default: return Unknown; // FIFO loads (and invalid registers, which fail the call)
            }
        };
        // The lanes and outputs the predicate enables: both masks while its register is unknown.
        std::array<Word, 2> masks{15, 15};
        std::size_t mask_count = 1;
        if (d.predicated) {
            const Value predicate = get(before, d.pred_reg, 0);
            masks = {d.predicate_masks[1], d.predicate_masks[0]};
            if (predicate.known) {
                masks[0] = d.predicate_masks[predicate.value != 0 ? 1 : 0];
            } else {
                mask_count = 2;
            }
        }
        for (std::size_t m = 0; m < mask_count; ++m) {
            const Word mask = masks[m];
            State state = before;
            std::array<Value, 2> xs{Unknown, Unknown}, ys{Unknown, Unknown};
            for (Word lane = 0; lane < 2; ++lane) {
                if (mask & (1U << lane)) {
                    xs[lane] = get(before, d.src_a[lane], lane);
                    ys[lane] = get(before, d.src_b[lane], lane);
                }
            }
            std::array<Value, 2> alu{Known(0), Known(0)};
            std::array<std::array<Flow, 2>, 2> flows{};
            std::array<std::size_t, 2> flow_counts{1, 1}; // Flow::Next
            for (Word lane = 0; lane < 2; ++lane) {
                if (!(mask & (1U << lane))) {
                    continue;
                }
                const Value x = xs[lane], y = ys[lane];
                const bool both = x.known && y.known;
                const Word a = x.value, b = y.value, imm = d.imm[lane];
                auto& flow = flows[lane];
                auto& flow_count = flow_counts[lane];
                const auto taken = [&](Word op) {
                    switch (op) {
                    case 17: case 25: return std::int32_t(a) < std::int32_t(b);
                    case 18: case 26: return a < b;
                    case 19: case 27: return std::int32_t(a) <= std::int32_t(b);
                    case 20: case 28: return a <= b;
                    default: return a == b;
                    }
                };
                Value value = Known(0); // what the interpreter leaves in an op without a result
                switch (d.op[lane]) {
                case 0: case 2: {
                    const Word result = d.op[lane] == 0 ? a + b : a - b;
                    value = both ? Known(result) : Unknown;
                    const bool carry = d.op[lane] == 0 ? result < a : result > a;
                    state.carry = both ? Known(carry ? 1U : 0U) : Unknown;
                    break;
                }
                case 1: case 3:
                    value = both && state.carry.known
                                ? Known(d.op[lane] == 1 ? a + b + state.carry.value : a - b - state.carry.value)
                                : Unknown;
                    break;
                case 4: case 6: {
                    const std::uint64_t product =
                        d.op[lane] == 4
                            ? std::uint64_t(std::int64_t(std::int32_t(a))) * std::uint64_t(std::int64_t(std::int32_t(b)))
                            : std::uint64_t{a} * b;
                    value = both ? Known(Word(product)) : Unknown;
                    state.carry = both ? Known(Word(product >> 32)) : Unknown;
                    break;
                }
                case 5: value = state.carry; break;
                case 8: value = x.known ? Known(Word(std::countl_zero(a))) : Unknown; break;
                case 9: value = both ? Known(a << (b & 31)) : Unknown; break;
                case 10: value = both ? Known(a >> (b & 31)) : Unknown; break;
                case 11: value = both ? Known(Word(std::int32_t(a) >> (b & 31))) : Unknown; break;
                case 12: value = both ? Known(a & b) : Unknown; break;
                case 13: value = both ? Known(~(a & b)) : Unknown; break;
                case 14: value = both ? Known(a | b) : Unknown; break;
                case 15: value = both ? Known(a ^ b) : Unknown; break;
                case 16: {
                    const Word dest = (imm >> 10) & 63, bits = (imm >> 5) & 31;
                    const Word bits_mask = (1U << bits) - 1;
                    value = both && dest < 32
                                ? Known((a & ~(bits_mask << dest)) | (((b >> (imm & 31)) & bits_mask) << dest))
                                : Unknown;
                    break;
                }
                case 17: case 18: case 19: case 20: case 21:
                    value = both ? Known(taken(d.op[lane]) ? ~0U : 0U) : Unknown;
                    break;
                case 22: // MME_READ of a register: its value is the engine's
                    value = Unknown;
                    if (both) {
                        effects.register_reads.push_back((a + b) & 0xffff);
                    } else {
                        effects.register_reads_known = false;
                    }
                    break;
                case 23: {
                    if (imm < 2) {
                        break; // the interpreter fails the call
                    }
                    // Entered, or skipped with a count of 0. Its last instruction may start it over: reached already,
                    // that instruction now continues here too.
                    const Word end = pc + imm - 1;
                    if (end < count &&
                        std::ranges::find(loops, std::pair<Word, Word>{end, pc + 1}) == loops.end()) {
                        loops.emplace_back(end, pc + 1);
                        for (const Word end_index : {end * 2, end * 2 + 1}) {
                            if (slot[end_index] >= 0) {
                                work.push_back(end_index);
                            }
                        }
                    }
                    flow_count = 0;
                    if (!x.known || a != 0) {
                        flow[flow_count++] = {Flow::Next, 0, false};
                    }
                    if (!x.known || a == 0) {
                        flow[flow_count++] = {Flow::Jump, pc + imm, false};
                    }
                    break;
                }
                case 24: flow[0] = {Flow::Jump, pc + (imm & 0x7fff), false}; break;
                case 25: case 26: case 27: case 28: case 29: {
                    const auto offset = std::int32_t(imm << 19) >> 19;
                    const Word target = Word(std::int32_t(pc) + offset);
                    const bool jumps = taken(d.op[lane]) == bool(imm & 0x8000);
                    flow_count = 0;
                    if (!both || jumps) {
                        flow[flow_count++] = offset == -4096 ? Flow{Flow::Stop, 0, false}
                                                             : Flow{Flow::Branch, target, (imm & 0x4000) != 0};
                    }
                    if (!both || !jumps) {
                        flow[flow_count++] = {Flow::Next, 0, false};
                    }
                    break;
                }
                case 30:
                    effects.data_ram = true;
                    value = Unknown;
                    if (x.known) {
                        effects.data_ram_reads.push_back(a);
                    } else {
                        effects.data_ram_reads_known = false;
                    }
                    break;
                case 31: effects.data_ram = true; break;
                default: break; // 7: the load barrier, which may run a FIFO DMA read (loads are unknown anyway)
                }
                alu[lane] = value;
                if (d.dst[lane] < 24) {
                    state.regs[d.dst[lane]] = value;
                }
            }
            const auto output = [&](Word selector) -> Value {
                switch (selector) {
                case 1: return alu[0];
                case 2: return alu[1];
                case 5: return Known(d.imm[0]);
                case 6: return Known(d.imm[1]);
                case 8: return Known(d.imm[0] >> 12);
                case 9: return Known(d.imm[1] >> 12);
                case 10: return Known((d.imm[0] << 16) | d.imm[1]);
                default: return Unknown; // FIFO loads (the rest fail the call)
                }
            };
            for (Word lane = 0; lane < 2; ++lane) {
                if (!(mask & (4U << lane))) {
                    continue;
                }
                if (d.out_method[lane]) {
                    const Value address = output(d.out_method[lane]);
                    state.method = address.known ? Known(address.value & 0xfff) : Unknown;
                    state.increment = address.known ? Known((address.value >> 12) & 15) : Unknown;
                }
                if (d.out_emit[lane]) {
                    if (state.method.known) {
                        effects.methods.push_back(state.method.value);
                    } else {
                        effects.methods_known = false;
                    }
                    // As the interpreter: no mask after the increment.
                    state.method = state.method.known && state.increment.known
                                       ? Known(state.method.value + state.increment.value)
                                       : Unknown;
                }
            }
            if (last) {
                continue; // an END before this instruction ends the call after it
            }
            // Lane 1's control flow overrides lane 0's; a loop's last instruction may also start it over.
            for (std::size_t i = 0; i < flow_counts[0]; ++i) {
                for (std::size_t j = 0; j < flow_counts[1]; ++j) {
                    Word next = pc + 1;
                    bool cancel_end = false, stopped = false;
                    for (const Flow& f : {flows[0][i], flows[1][j]}) {
                        if (f.kind == Flow::Jump || f.kind == Flow::Branch) {
                            next = f.pc;
                        }
                        if (f.kind == Flow::Branch) {
                            cancel_end = f.cancel_end;
                        }
                        stopped |= f.kind == Flow::Stop;
                    }
                    if (stopped) {
                        continue;
                    }
                    const bool end_next = d.end_next && !cancel_end;
                    reach(next, end_next, state);
                    for (const auto& [end, repeat] : loops) {
                        if (end == pc) {
                            reach(repeat, end_next, state);
                        }
                    }
                }
            }
        }
    }
    SortUnique(effects.methods);
    SortUnique(effects.data_ram_reads);
    SortUnique(effects.register_reads);
    return effects;
}

/// Whether a call could run whole on the split's back (FrontRunOnBack), or the FIRST reason it could not, in this order.
enum class Eligibility : std::uint8_t {
    Eligible,
    NoFifoRead,      ///< no constant 0x158 among its methods: it reads memory another way, or computes that method
    DmaRead,         ///< 0x157 (MME_DMA_READ): the words land in the front's data RAM
    ComputedMethod,  ///< a write's method is computed (or the analysis hit its cap)
    DataRam,         ///< DREAD/DWRITE: the data RAM is the front's
    RegisterRead,    ///< MME_READ: the back's register copy can diverge from the front's (MOB-B1), or the address is computed
    NotBackWritable, ///< it can write a method whose effect the front tracks (the predicate of the engine)
    Count,
};
inline constexpr std::size_t EligibilityCount = static_cast<std::size_t>(Eligibility::Count);

[[nodiscard]] constexpr const char* EligibilityName(Eligibility eligibility) {
    switch (eligibility) {
    case Eligibility::Eligible: return "eligible";
    case Eligibility::NoFifoRead: return "no FIFO read";
    case Eligibility::DmaRead: return "uses 0x157";
    case Eligibility::ComputedMethod: return "computed method";
    case Eligibility::DataRam: return "data RAM";
    case Eligibility::RegisterRead: return "reads a register";
    case Eligibility::NotBackWritable: return "not back-writable";
    case Eligibility::Count: break;
    }
    return "?";
}

struct Verdict {
    Eligibility eligibility{Eligibility::Eligible};
    Word method{}; ///< NotBackWritable: the first (lowest) method the predicate refuses; RegisterRead: the first (lowest)
                   ///< register read, 0 when an address is computed
};

/// `back_writable(method)`: whether a macro the back runs may write `method` (the engine's table).
template <class BackWritable>
[[nodiscard]] Verdict Classify(const Effects& effects, BackWritable&& back_writable) {
    const auto has = [&](Word method) { return std::ranges::binary_search(effects.methods, method); };
    if (!has(MmeDmaReadFifoed)) {
        return {Eligibility::NoFifoRead, 0};
    }
    if (has(MmeDmaRead)) {
        return {Eligibility::DmaRead, 0};
    }
    if (!effects.methods_known) {
        return {Eligibility::ComputedMethod, 0};
    }
    if (effects.data_ram) {
        return {Eligibility::DataRam, 0};
    }
    // MOB-B1: a macro on the back reads the back's register copy, which can differ from the front's (the AMD
    // logic_op.enable tweak in RasterizerVulkan::UpdateDynamicStates writes only the back's); the set of such writes is
    // not enumerated, so any register read refuses, and so does a read whose address is computed.
    if (!effects.register_reads_known || !effects.register_reads.empty()) {
        return {Eligibility::RegisterRead, effects.register_reads.empty() ? 0 : effects.register_reads.front()};
    }
    for (const Word method : effects.methods) {
        if (!back_writable(method)) {
            return {Eligibility::NotBackWritable, method};
        }
    }
    return {Eligibility::Eligible, 0};
}

} // namespace Tegra::MacroEffects

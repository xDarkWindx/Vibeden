// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// video_core/macro_effects.h: the methods, data RAM use and reads a native macro call can have on any path, against
// hand-assembled macros and, as the soundness oracle, against the real TuringMacroInterpreter on random macros and
// parameters. Run by tools/frame-stats-harness and by tests.exe.

#include <algorithm>
#include <array>
#include <cstdint>
#include <random>
#include <set>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/macro_effects.h"

namespace {

using Tegra::TuringMacroInterpreter;
using Word = std::uint32_t;
namespace ME = Tegra::MacroEffects;

// Opcodes and selectors of TuringMacroInterpreter.
enum Op : std::uint8_t {
    Add = 0, Sub = 2, Ext = 7, Or = 14, Read = 22, Loop = 23, Jump = 24, Blt = 25, Beq = 29, DRead = 30, DWrite = 31,
};
constexpr std::uint8_t Zero = 24, Imm = 25, ImmOther = 26, Load0 = 28, Load1 = 29;
constexpr std::uint8_t OutAlu0 = 1, OutLoad0 = 3, OutImm0 = 5, OutImm1 = 6;

struct Lane {
    std::uint8_t op = Add, dst = Zero, a = Zero, b = Zero;
    std::uint16_t imm = 0;
    std::uint8_t method = 0, emit = 0;
};
struct Ins {
    Lane l0{}, l1{};
    bool end = false;
    std::uint8_t pred_mode = 0, pred_reg = Zero;
};

std::array<Word, 3> Encode(const Ins& ins) {
    std::array<Word, 3> bits{}; // bits[0] is code word 2 (TuringMacroInterpreter::Decode)
    const auto set = [&](Word low, Word count, Word value) {
        for (Word i = 0; i < count; ++i) {
            const Word position = low + i;
            bits[position / 32] |= ((value >> i) & 1U) << (position % 32);
        }
    };
    set(0, 1, ins.end ? 1 : 0);
    set(1, 4, ins.pred_mode);
    set(5, 5, ins.pred_reg);
    const std::array<Lane, 2> lanes{ins.l0, ins.l1};
    for (Word lane = 0; lane < 2; ++lane) {
        const Lane& l = lanes[lane];
        set(10 + lane * 36, 5, l.op);
        set(15 + lane * 36, 5, l.dst);
        set(20 + lane * 36, 5, l.a);
        set(25 + lane * 36, 5, l.b);
        set(30 + lane * 36, 16, l.imm);
        set(82 + lane * 7, 3, l.method);
        set(85 + lane * 7, 4, l.emit);
    }
    return {bits[2], bits[1], bits[0]};
}

struct Macro {
    std::vector<Word> raw;
    std::vector<TuringMacroInterpreter::Instruction> decoded;
    explicit Macro(const std::vector<Ins>& code) {
        for (const Ins& ins : code) {
            const auto words = Encode(ins);
            raw.insert(raw.end(), words.begin(), words.end());
        }
        for (std::size_t pc = 0; pc < code.size(); ++pc) {
            decoded.push_back(TuringMacroInterpreter::Decode(std::span<const Word, 3>{raw.data() + pc * 3, 3}));
        }
    }
    [[nodiscard]] ME::Effects Analyze(Word start = 0) const {
        return ME::Analyze(decoded, start);
    }
    /// The methods a real run emits (the FIFO DMA methods stay inside the interpreter).
    [[nodiscard]] std::set<Word> Run(std::vector<Word> parameters, bool* success = nullptr) const {
        TuringMacroInterpreter interpreter;
        std::set<Word> emitted;
        const auto memory_read = [](std::uint64_t, std::span<Word> words) {
            std::ranges::fill(words, 7U);
            return true;
        };
        const auto result = interpreter.Execute(
            raw, 0, parameters, [](Word) { return 0U; },
            [&](Word method, Word) {
                emitted.insert(method);
                return true;
            }, memory_read);
        if (success != nullptr) {
            *success = result.success;
        }
        return emitted;
    }
};

/// Emits `value` (imm of lane 1) to the method in lane 0's imm (method & 0xfff, increment imm >> 12).
Ins EmitConst(std::uint16_t method_imm, std::uint16_t value = 0, bool end = false) {
    Ins ins;
    ins.l0.imm = method_imm;
    ins.l0.method = OutImm0;
    ins.l0.emit = OutImm1;
    ins.l1.imm = value;
    ins.end = end;
    return ins;
}
Ins Nop(bool end = false) {
    Ins ins;
    ins.end = end;
    return ins;
}
/// r[dst] = parameter (load 0).
Ins LoadReg(std::uint8_t dst) {
    Ins ins;
    ins.l0 = {Add, dst, Load0, Zero};
    return ins;
}

std::vector<Word> Methods(std::initializer_list<Word> list) {
    return std::vector<Word>(list);
}

} // Anonymous namespace

TEST_CASE("macro effects: straight-line constant methods, only up to the END", "[macro-effects]") {
    // The END on instruction 1 makes instruction 2 the last; instruction 3 never runs.
    const Macro macro({EmitConst(0x100), Nop(true), EmitConst(0x200), EmitConst(0x300)});
    const auto effects = macro.Analyze();
    CHECK(effects.methods == Methods({0x100, 0x200}));
    CHECK(effects.methods_known);
    CHECK_FALSE(effects.data_ram);
    CHECK(effects.complete);
    bool ok = false;
    CHECK(macro.Run({}, &ok) == std::set<Word>{0x100, 0x200});
    CHECK(ok);
}

TEST_CASE("macro effects: a branch on a parameter takes the union of both sides", "[macro-effects]") {
    Ins branch;
    branch.l0 = {Beq, Zero, 0, Zero, static_cast<std::uint16_t>(0x8000 | 3)}; // r0 == 0: to pc 1 + 3 = 4
    const Macro macro({LoadReg(0), branch, EmitConst(0x111, 0, true), Nop(), EmitConst(0x222, 0, true), Nop()});
    const auto effects = macro.Analyze();
    CHECK(effects.methods == Methods({0x111, 0x222}));
    CHECK(effects.methods_known);
    CHECK(macro.Run({0}) == std::set<Word>{0x222});
    CHECK(macro.Run({1}) == std::set<Word>{0x111});
    // A known condition follows one side only.
    Ins known = branch;
    known.l0.a = Zero; // 0 == 0: always taken
    const Macro one_side({LoadReg(0), known, EmitConst(0x111, 0, true), Nop(), EmitConst(0x222, 0, true), Nop()});
    CHECK(one_side.Analyze().methods == Methods({0x222}));
}

TEST_CASE("macro effects: a loop body, a constant method per iteration and one carried over iterations",
          "[macro-effects]") {
    Ins loop;
    loop.l0 = {Loop, Zero, 0, Zero, 3}; // body: pc 2 and 3 (r0 times)
    {
        const Macro macro({LoadReg(0), loop, EmitConst(0x300), Nop(), EmitConst(0x400, 0, true), Nop()});
        const auto effects = macro.Analyze();
        CHECK(effects.methods == Methods({0x300, 0x400}));
        CHECK(effects.methods_known);
        CHECK(macro.Run({0}) == std::set<Word>{0x400});
        CHECK(macro.Run({3}) == std::set<Word>{0x300, 0x400});
    }
    {
        // The method is set once before the loop with increment 1; the body only emits: the method after one
        // iteration differs from the method before it, so the join says "computed".
        Ins set_method;
        set_method.l0.imm = 0x1300;
        set_method.l0.method = OutImm0;
        Ins emit_only;
        emit_only.l0.emit = OutImm1;
        const Macro macro({LoadReg(0), set_method, loop, emit_only, Nop(), EmitConst(0x400, 0, true), Nop()});
        // LOOP at pc 2 now: body pc 3 and 4.
        const auto effects = macro.Analyze();
        CHECK_FALSE(effects.methods_known);
        CHECK(std::ranges::binary_search(effects.methods, 0x300U));
        CHECK(macro.Run({3}) == std::set<Word>{0x300, 0x301, 0x302, 0x400});
    }
}

TEST_CASE("macro effects: a method from a parameter is not known", "[macro-effects]") {
    Ins computed;
    computed.l0.method = OutLoad0; // the method is the parameter
    computed.l0.emit = OutImm1;
    const Macro macro({computed, Nop(true), Nop()});
    const auto effects = macro.Analyze();
    CHECK_FALSE(effects.methods_known);
    CHECK(effects.methods.empty());
    // A method computed from constants only is known.
    Ins from_alu;
    from_alu.l0 = {Add, Zero, Imm, ImmOther, 0x120};
    from_alu.l1.imm = 3;
    from_alu.l0.method = OutAlu0; // 0x120 + 3
    from_alu.l0.emit = OutImm1;
    const auto constant = Macro({from_alu, Nop(true), Nop()}).Analyze();
    CHECK(constant.methods_known);
    CHECK(constant.methods == Methods({0x123}));
}

TEST_CASE("macro effects: data RAM use and its read addresses; register reads", "[macro-effects]") {
    Ins write;
    write.l0 = {DWrite, Zero, Zero, Zero};
    CHECK(Macro({write, Nop(true), Nop()}).Analyze().data_ram);
    Ins read;
    read.l0 = {DRead, 0, Imm, Zero, 5};
    const auto reads = Macro({read, Nop(true), Nop()}).Analyze();
    CHECK(reads.data_ram);
    CHECK(reads.data_ram_reads == Methods({5}));
    CHECK(reads.data_ram_reads_known);
    Ins unknown_read;
    unknown_read.l0 = {DRead, 0, Load0, Zero};
    CHECK_FALSE(Macro({unknown_read, Nop(true), Nop()}).Analyze().data_ram_reads_known);
    Ins state_read;
    state_read.l0 = {Read, 0, Imm, Zero, 0x44};
    const auto registers = Macro({state_read, Nop(true), Nop()}).Analyze();
    CHECK(registers.register_reads == Methods({0x44}));
    CHECK_FALSE(registers.data_ram);
    CHECK_FALSE(Macro({EmitConst(0x100), Nop(true), Nop()}).Analyze().data_ram);
}

TEST_CASE("macro effects: the method increment across a multi-word emit", "[macro-effects]") {
    Ins two;
    two.l0.imm = 0x1000 | 0x200; // increment 1
    two.l0.method = OutImm0;
    two.l0.emit = OutImm1;
    two.l1.emit = OutImm1; // the second word goes to the incremented method
    Ins more;
    more.l0.emit = OutImm1; // and a third, in the next instruction
    const Macro macro({two, more, Nop(true), Nop()});
    CHECK(macro.Analyze().methods == Methods({0x200, 0x201, 0x202}));
    CHECK(macro.Run({}) == std::set<Word>{0x200, 0x201, 0x202});
    Ins by_two = two;
    by_two.l0.imm = 0x2000 | 0x200;
    CHECK(Macro({by_two, Nop(true), Nop()}).Analyze().methods == Methods({0x200, 0x202}));
}

TEST_CASE("macro effects: a branch that stops the call ends that path", "[macro-effects]") {
    Ins stop;
    stop.l0 = {Beq, Zero, Zero, Zero, static_cast<std::uint16_t>(0x8000 | 0x1000)}; // offset -4096, taken
    const Macro macro({stop, EmitConst(0x500, 0, true), Nop()});
    const auto effects = macro.Analyze();
    CHECK(effects.methods.empty());
    CHECK(effects.methods_known);
}

TEST_CASE("macro effects: the work cap answers conservatively", "[macro-effects]") {
    Ins branch;
    branch.l0 = {Beq, Zero, 0, Zero, static_cast<std::uint16_t>(0x8000 | 3)};
    const Macro macro({LoadReg(0), branch, EmitConst(0x111, 0, true), Nop(), EmitConst(0x222, 0, true), Nop()});
    const auto capped = ME::Analyze(macro.decoded, 0, 2);
    CHECK_FALSE(capped.complete);
    CHECK_FALSE(capped.methods_known);
    CHECK(capped.data_ram);
    CHECK_FALSE(capped.register_reads_known);
    CHECK(ME::Analyze(macro.decoded, 0, 1000).complete);
}

TEST_CASE("macro effects: eligibility, the first reason in order", "[macro-effects]") {
    const auto all = [](Word) { return true; };
    const auto below_0x300 = [](Word method) { return method < 0x300; };
    // The FIFO DMA read: address, then the count, then the load barrier that reads.
    Ins barrier;
    barrier.l0 = {Ext, Zero, Imm, ImmOther, 0x1000};
    barrier.l1.imm = 1;
    const std::vector<Ins> fifo{EmitConst(0x154), EmitConst(0x155), EmitConst(0x158, 2), barrier};
    const auto with = [&](std::vector<Ins> tail) {
        std::vector<Ins> code = fifo;
        code.insert(code.end(), tail.begin(), tail.end());
        code.push_back(Nop(true));
        code.push_back(Nop());
        return Macro(code).Analyze();
    };
    CHECK(ME::Classify(with({EmitConst(0x200)}), all).eligibility == ME::Eligibility::Eligible);
    CHECK(ME::Classify(Macro({EmitConst(0x200), Nop(true), Nop()}).Analyze(), all).eligibility ==
          ME::Eligibility::NoFifoRead);
    Ins computed;
    computed.l0.method = OutLoad0;
    computed.l0.emit = OutImm1;
    Ins dwrite;
    dwrite.l0 = {DWrite, Zero, Zero, Zero};
    CHECK(ME::Classify(with({EmitConst(0x157), computed, dwrite}), all).eligibility == ME::Eligibility::DmaRead);
    CHECK(ME::Classify(with({computed, dwrite, EmitConst(0x400)}), below_0x300).eligibility ==
          ME::Eligibility::ComputedMethod);
    CHECK(ME::Classify(with({dwrite, EmitConst(0x400)}), below_0x300).eligibility == ME::Eligibility::DataRam);
    // MOB-B1: any register read refuses (the back's copy can diverge), after DataRam and before NotBackWritable.
    Ins read_const;
    read_const.l0 = {Read, 0, Imm, Zero, 0x671};
    Ins read_low;
    read_low.l0 = {Read, 0, Imm, Zero, 0x44};
    Ins read_computed;
    read_computed.l0 = {Read, 0, Load0, Zero};
    const auto reg_read = ME::Classify(with({read_const, EmitConst(0x200)}), all);
    CHECK(reg_read.eligibility == ME::Eligibility::RegisterRead);
    CHECK(reg_read.method == 0x671);
    const auto reg_first = ME::Classify(with({read_const, read_low, EmitConst(0x200)}), all);
    CHECK(reg_first.eligibility == ME::Eligibility::RegisterRead);
    CHECK(reg_first.method == 0x44);
    const auto reg_computed = ME::Classify(with({read_computed, EmitConst(0x200)}), all);
    CHECK_FALSE(with({read_computed}).register_reads_known);
    CHECK(reg_computed.eligibility == ME::Eligibility::RegisterRead);
    CHECK(reg_computed.method == 0);
    // The reviewer's probe: FIFO DMA (0x158), MME_READ(0x671), emit of 0x556, otherwise eligible.
    CHECK(ME::Classify(with({read_const, EmitConst(0x556)}), all).eligibility == ME::Eligibility::RegisterRead);
    CHECK(ME::Classify(with({EmitConst(0x556)}), all).eligibility == ME::Eligibility::Eligible);
    // Order: data RAM first, then the register read, then the writable predicate.
    CHECK(ME::Classify(with({dwrite, read_const, EmitConst(0x400)}), below_0x300).eligibility ==
          ME::Eligibility::DataRam);
    CHECK(ME::Classify(with({read_const, EmitConst(0x400)}), below_0x300).eligibility ==
          ME::Eligibility::RegisterRead);
    const auto refused = ME::Classify(with({EmitConst(0x500), EmitConst(0x400)}), below_0x300);
    CHECK(refused.eligibility == ME::Eligibility::NotBackWritable);
    CHECK(refused.method == 0x400);
    // The real interpreter does read memory there (the class of a macro the counter sees).
    bool read = false;
    TuringMacroInterpreter interpreter;
    std::vector<Word> parameters;
    std::vector<Ins> fifo_code = fifo;
    fifo_code.push_back(Nop(true));
    fifo_code.push_back(Nop());
    const Macro fifo_macro(fifo_code);
    const auto memory_read = [&](std::uint64_t, std::span<Word>) {
        read = true;
        return true;
    };
    const auto result = interpreter.Execute(
        fifo_macro.raw, 0, parameters, [](Word) { return 0U; }, [](Word, Word) { return true; }, memory_read);
    CHECK(result.success);
    CHECK(read);
}

TEST_CASE("macro effects: random macros, every method a real run emits is in the analysed set", "[macro-effects]") {
    std::mt19937 rng(20261118);
    const auto pick = [&](auto&& list) { return list[rng() % std::size(list)]; };
    constexpr std::array<std::uint8_t, 26> ops{0, 0, 1, 2, 3, 4, 5, 6, 9, 10, 12, 14, 15, 16, 17, 18, 19, 20, 21, 22,
                                               23, 24, 25, 29, 30, 31};
    constexpr std::array<std::uint8_t, 10> sources{0, 1, 2, 3, 24, 25, 26, 27, 28, 29};
    constexpr std::array<std::uint8_t, 6> dsts{0, 1, 2, 3, 24, 24};
    constexpr std::array<std::uint8_t, 10> outs{0, 0, 1, 2, 3, 4, 5, 6, 9, 10};
    constexpr std::array<std::uint16_t, 8> methods{0x154, 0x155, 0x158, 0x157, 0x1100, 0x2120, 0x130, 0x1ff};
    std::uint64_t runs_with_emits = 0, runs_unknown = 0, misses = 0, reads_checked = 0;
    for (int trial = 0; trial < 6000; ++trial) {
        std::vector<Ins> code;
        // Registers 0..3 from the parameters, so that the body rarely fails on an uninitialized read.
        Ins init_a, init_b;
        init_a.l0 = {Add, 0, Load0, Zero};
        init_a.l1 = {Add, 1, Load1, Zero};
        init_b.l0 = {Add, 2, Load0, Zero};
        init_b.l1 = {Add, 3, Load1, Zero};
        code.push_back(init_a);
        code.push_back(init_b);
        const int body = 3 + static_cast<int>(rng() % 8);
        for (int i = 0; i < body; ++i) {
            Ins ins;
            for (Lane* lane : {&ins.l0, &ins.l1}) {
                lane->op = pick(ops);
                lane->dst = pick(dsts);
                lane->a = pick(sources);
                lane->b = pick(sources);
                lane->imm = static_cast<std::uint16_t>(rng() % 3 == 0 ? pick(methods) : rng() & 0xffff);
                if (lane->op == Loop) {
                    lane->imm = static_cast<std::uint16_t>(2 + rng() % 3);
                } else if (lane->op == Jump) {
                    lane->imm = static_cast<std::uint16_t>(1 + rng() % 3);
                } else if (lane->op >= Blt && lane->op <= Beq) {
                    const int offset = static_cast<int>(rng() % 7) - 3;
                    lane->imm = static_cast<std::uint16_t>((offset & 0x1fff) | (rng() & 0xc000));
                }
                lane->method = pick(outs);
                lane->emit = pick(outs);
                if (lane->method == 3 || lane->method == 4) {
                    lane->method = rng() % 4 == 0 ? lane->method : 5; // mostly constant methods
                }
            }
            if (rng() % 8 == 0) { // a FIFO DMA load barrier
                ins.l0 = {Ext, Zero, Imm, ImmOther, 0x1000};
                ins.l1.imm = 1;
            }
            if (rng() % 4 == 0) {
                ins.pred_mode = static_cast<std::uint8_t>(rng() % 16);
                ins.pred_reg = pick(sources);
            }
            ins.end = rng() % 6 == 0;
            code.push_back(ins);
        }
        code.push_back(Nop(true));
        code.push_back(Nop());
        const Macro macro(code);
        const auto effects = macro.Analyze();
        REQUIRE(effects.complete);
        for (int run = 0; run < 3; ++run) {
            std::vector<Word> parameters(24);
            for (Word& p : parameters) {
                p = rng() % 5 == 0 ? static_cast<Word>(rng()) : static_cast<Word>(rng() % 4);
            }
            TuringMacroInterpreter interpreter;
            std::set<Word> emitted;
            std::set<Word> registers;
            bool memory = false;
            const auto memory_read = [&](std::uint64_t, std::span<Word> words) {
                memory = true;
                std::ranges::fill(words, 1U);
                return true;
            };
            interpreter.Execute(
                macro.raw, 0, parameters,
                [&](Word address) {
                    registers.insert(address);
                    return 0U;
                },
                [&](Word method, Word) {
                    emitted.insert(method);
                    return true;
                }, memory_read);
            if (memory && effects.methods_known) {
                // The read came through MME_DMA_READ_FIFOED, which the interpreter consumes itself.
                CHECK(std::ranges::binary_search(effects.methods, ME::MmeDmaReadFifoed));
            }
            if (!effects.data_ram) {
                CHECK(std::ranges::all_of(interpreter.dram, [](Word w) { return w == 0; }));
            }
            if (effects.register_reads_known) {
                for (const Word address : registers) {
                    if (!std::ranges::binary_search(effects.register_reads, address)) {
                        ++misses;
                    }
                    ++reads_checked;
                }
            }
            if (!effects.methods_known) {
                ++runs_unknown;
                continue;
            }
            runs_with_emits += emitted.empty() ? 0 : 1;
            for (const Word method : emitted) {
                if (!std::ranges::binary_search(effects.methods, method)) {
                    ++misses;
                    UNSCOPED_INFO("trial " << trial << " method 0x" << std::hex << method);
                }
            }
        }
    }
    CHECK(misses == 0);
    // Not vacuous: many runs with known methods emitted something, and register reads were checked.
    CHECK(runs_with_emits > 2000);
    CHECK(runs_unknown > 100);
    CHECK(reads_checked > 100);
}

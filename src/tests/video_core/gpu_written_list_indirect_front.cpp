// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 8.6, SL-5, the compute kind: the placeholders, the slot table, the tagged dry run against
// the real TuringMacroInterpreter, and ComputeFront with a stand-in engine (video_core/gpu_written_list_indirect.h and
// gpu_written_list_indirect_front.h); the draw kind (DrawFront) and its list_draw_on_back veto (OwnedByBack, with the
// real MacroOnBack::Ownership). Run by tools/gpu-written-lists-harness and by tests.exe.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/gpu_written_list_indirect.h"
#include "video_core/gpu_written_list_indirect_front.h"
#include "video_core/macro_on_back.h"
#include "video_core/macro_turing.h"

namespace {

namespace LI = VideoCommon::ListIndirect;
using Tegra::TuringMacroInterpreter;
using Word = std::uint32_t;

// Opcodes and selectors of TuringMacroInterpreter (as src/tests/video_core/macro_effects.cpp).
enum Op : std::uint8_t {
    Add = 0, Ext = 7, Shl = 9, Or = 14, Loop = 23, Jump = 24, Blt = 25, Beq = 29, DRead = 30, DWrite = 31,
};
constexpr std::uint8_t Zero = 24, Imm = 25, ImmOther = 26, Load0 = 28, Load1 = 29;
constexpr std::uint8_t OutAlu0 = 1, OutAlu1 = 2, OutLoad0 = 3, OutImm0 = 5;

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

std::vector<LI::MacroInstruction> Decode(const std::vector<Ins>& code) {
    std::vector<LI::MacroInstruction> decoded;
    for (const Ins& ins : code) {
        const auto words = Encode(ins);
        decoded.push_back(TuringMacroInterpreter::Decode(std::span<const Word, 3>{words.data(), 3}));
    }
    return decoded;
}

Ins Nop(bool end = false) {
    Ins ins;
    ins.end = end;
    return ins;
}
/// dram[address] = parameter (load 0).
Ins Store(std::uint16_t address, bool end = false) {
    Ins ins;
    ins.l0 = {DWrite, Zero, Imm, Load0, address};
    ins.end = end;
    return ins;
}
/// Emits dram[address] (lane 1) to the method of lane 0's imm, when it has one (else the method goes on).
Ins EmitDataRam(std::uint16_t address, std::uint16_t method_imm, bool end = false) {
    Ins ins;
    ins.l1 = {DRead, Zero, Imm, Zero, address};
    ins.l0.imm = method_imm;
    ins.l0.method = method_imm != 0 ? OutImm0 : 0;
    ins.l0.emit = OutAlu1;
    ins.end = end;
    return ins;
}
/// Emits `selector`'s value to `method`.
Ins EmitTo(std::uint16_t method, std::uint8_t selector, std::uint8_t a = Zero, bool end = true) {
    Ins ins;
    ins.l0 = {Add, Zero, a, Zero, method, OutImm0, selector};
    ins.end = end;
    return ins;
}

/// Ocarina of Time's shape (the reference's header): 0xe74 stores the three words in the data RAM, 0xe76 writes them
/// into the inline QMD's grid, 0xe7a uploads them.
const std::vector<LI::MacroInstruction> kStore = Decode({Store(0x10), Store(0x11), Store(0x12, true), Nop()});
const std::vector<LI::MacroInstruction> kGrid = Decode(
    {EmitDataRam(0x10, 0x1000 | LI::InlineQmdGridFirst), EmitDataRam(0x11, 0), EmitDataRam(0x12, 0, true), Nop()});
const std::vector<LI::MacroInstruction> kUpload = Decode(
    {EmitDataRam(0x10, LI::UploadData), EmitDataRam(0x11, 0), EmitDataRam(0x12, 0, true), Nop()}); // Increment 0: one port

/// The engine around ComputeFront, as KeplerCompute's front gives it (its Context).
struct Engine {
    std::array<Word, 0xc00> data_ram{};
    std::array<Word, 0x1000> registers{};
    std::unique_ptr<LI::SlotTable> slots = std::make_unique<LI::SlotTable>();
    std::map<Word, std::array<Word, LI::SlotWords>> slot_words; ///< What the host GPU copied into each slot
    std::vector<std::pair<Word, Word>> emitted;
    std::vector<Word> released;
    std::vector<std::pair<Word, Word>> set_registers;
    std::vector<Word> owed; ///< SendOwed, in order
    int reads{};
    LI::ComputeFront front;

    /// A linear inline upload of one line was executed (the front's registers, as FrontApply keeps them).
    void LinearUpload(bool linear = true, Word lines = 1) {
        registers[LI::UploadExec] = linear ? 1 : 0;
        registers[LI::UploadLineCount] = lines;
    }
};

struct Context {
    std::span<const LI::MacroInstruction> code;
    std::uint64_t generation;
    std::uint32_t start;
    std::vector<Word>& params;
    std::span<Word> data_ram;
    std::span<const Word> registers;
    LI::SlotTable& slot_table;
    Engine& engine;

    void Emit(Word method, Word value) {
        engine.registers[method] = value;
        engine.emitted.emplace_back(method, value);
    }
    void Release(Word slot) {
        engine.released.push_back(slot);
        CHECK(slot_table.Release(slot));
    }
    void ReadSlots(std::span<const Word> read, std::span<Word> words) {
        ++engine.reads;
        REQUIRE(words.size() == read.size() * LI::SlotWords);
        for (std::size_t i = 0; i < read.size(); ++i) {
            const auto& slot = engine.slot_words.at(read[i]);
            std::copy(slot.begin(), slot.end(), words.begin() + static_cast<std::ptrdiff_t>(i * LI::SlotWords));
        }
    }
    void SetRegister(Word method, Word value) {
        engine.registers[method] = value;
        engine.set_registers.emplace_back(method, value);
    }
    void SendOwed(Word placeholder) {
        // Right after the data word it is: the emit before is that word.
        REQUIRE_FALSE(engine.emitted.empty());
        CHECK(engine.emitted.back() == std::pair<Word, Word>{LI::UploadData, placeholder});
        engine.owed.push_back(placeholder);
    }
};

Context Make(Engine& engine, const std::vector<LI::MacroInstruction>& code, std::vector<Word>& params) {
    return Context{code, 1, 0, params, engine.data_ram, engine.registers, *engine.slots, engine};
}

/// The DmaPusher's part: an entry of three words for the call about to run, carried in a new slot.
Word Carry(Engine& engine, const std::vector<LI::MacroInstruction>& code, std::array<Word, LI::SlotWords> words,
           std::vector<Word>& params) {
    const auto slot = engine.slots->Acquire();
    REQUIRE(slot);
    engine.slot_words[*slot] = words;
    std::vector<Word> none;
    Context prepare = Make(engine, code, none);
    LI::ReadBack refusal{};
    REQUIRE(engine.front.PrepareCall(prepare, *slot, LI::SlotWords, refusal));
    params.clear();
    for (Word k = 0; k < LI::SlotWords; ++k) {
        params.push_back(LI::Placeholder(*slot, k));
    }
    return *slot;
}

bool RunCall(Engine& engine, const std::vector<LI::MacroInstruction>& code, std::vector<Word>& params,
             bool& concretized, LI::ReadBack& reason) {
    Context call = Make(engine, code, params);
    return engine.front.Run(call, concretized, reason);
}

} // Anonymous namespace

TEST_CASE("ListIndirect: placeholders name a slot and a word, and a grid is one slot's three in order",
          "[gpu-written-list-indirect]") {
    for (const Word slot : {0U, 1U, 77U, LI::SlotCount - 1}) {
        for (Word word = 0; word < LI::SlotWords; ++word) {
            const Word value = LI::Placeholder(slot, word);
            CHECK(LI::IsPlaceholder(value));
            CHECK(LI::PlaceholderSlot(value) == slot);
            CHECK(LI::PlaceholderWord(value) == word);
        }
        CHECK(LI::GridSlot(LI::Placeholder(slot, 0), LI::Placeholder(slot, 1), LI::Placeholder(slot, 2)) == slot);
        // The scheduler's empty grid check passes placeholders (native_qmd.h: x, y & 0xffff, z & 0xffff non-zero).
        CHECK((LI::Placeholder(slot, 0) != 0 && (LI::Placeholder(slot, 1) & 0xffff) != 0 &&
               (LI::Placeholder(slot, 2) & 0xffff) != 0));
    }
    // Words of two slots, out of order, or a constant among them: not a grid of one slot.
    CHECK_FALSE(LI::GridSlot(LI::Placeholder(3, 0), LI::Placeholder(4, 1), LI::Placeholder(3, 2)));
    CHECK_FALSE(LI::GridSlot(LI::Placeholder(3, 1), LI::Placeholder(3, 0), LI::Placeholder(3, 2)));
    CHECK_FALSE(LI::GridSlot(LI::Placeholder(3, 0), 1, 1));
    CHECK(LI::AnyPlaceholder(LI::Placeholder(3, 0), 1, 1));
    CHECK_FALSE(LI::AnyPlaceholder(64, 1, 1));
    // The magic with a word index past the last, or plain values, are the guest's own words.
    CHECK_FALSE(LI::IsPlaceholder(LI::PlaceholderMagic | 3));
    CHECK_FALSE(LI::IsPlaceholder(0x12345678));
    CHECK_FALSE(LI::IsPlaceholder(0));
}

TEST_CASE("ListIndirect: the slot table gives free slots, counts the front's uses, and the back's QMD holds",
          "[gpu-written-list-indirect]") {
    auto table = std::make_unique<LI::SlotTable>();
    const auto a = table->Acquire();
    const auto b = table->Acquire();
    REQUIRE(a);
    REQUIRE(b);
    CHECK(*a != *b);
    CHECK(table->Held(*a));
    // The front's uses: the last drop says so once.
    table->FrontHold(*a);
    table->FrontHold(*a);
    CHECK_FALSE(table->FrontDrop(*a));
    CHECK(table->FrontDrop(*a));
    CHECK_FALSE(table->FrontDrop(*a)); // Nothing left to drop
    CHECK(table->Release(*a));
    CHECK_FALSE(table->Held(*a));
    CHECK_FALSE(table->Release(*a)); // A release without a hold is the caller's error: nothing changes
    // The back's QMD hold keeps a slot after the front let go, until another QMD is written at that address.
    table->NoteQmdGrid(0x1000, LI::Placeholder(*b, 0), LI::Placeholder(*b, 1), LI::Placeholder(*b, 2));
    CHECK(table->Holds(*b) == 2);
    CHECK(table->Release(*b)); // The front's
    CHECK(table->Held(*b));
    table->NoteQmdGrid(0x2000, 5, 1, 1); // Another address, no placeholder: nothing changes
    CHECK(table->Holds(*b) == 1);
    CHECK(table->QmdHolders() == 1);
    table->NoteQmdGrid(0x1000, LI::Placeholder(*b, 0), LI::Placeholder(*b, 1), LI::Placeholder(*b, 2));
    CHECK(table->Holds(*b) == 1); // The same slot written again: held once, by the new QMD
    table->NoteQmdGrid(0x1000, 7, 1, 1);
    CHECK_FALSE(table->Held(*b));
    CHECK(table->QmdHolders() == 0);
    // Every slot held: none to give, until one is let go.
    while (table->Acquire()) {
    }
    CHECK_FALSE(table->Acquire());
    CHECK(table->Release(*a));
    CHECK(table->Acquire() == a);
}

TEST_CASE("ListIndirect front: Ocarina's three macros run on placeholders: data RAM, QMD grid, linear upload",
          "[gpu-written-list-indirect]") {
    Engine engine;
    engine.LinearUpload();
    std::vector<Word> params;
    const Word slot = Carry(engine, kStore, {40, 2, 3}, params);
    bool concretized{};
    LI::ReadBack reason{};
    REQUIRE(RunCall(engine, kStore, params, concretized, reason));
    std::vector<Word> no_params;
    REQUIRE(RunCall(engine, kGrid, no_params, concretized, reason));
    // 0xe7a: a linear upload of one line takes the words: owed words, each sent right after its data word.
    REQUIRE(RunCall(engine, kUpload, no_params, concretized, reason));
    CHECK_FALSE(concretized);
    CHECK(engine.owed == std::vector<Word>{LI::Placeholder(slot, 0), LI::Placeholder(slot, 1), LI::Placeholder(slot, 2)});
    CHECK(engine.reads == 0);
    // The upload's data port holds the last of them, for a macro that reads it back.
    CHECK(engine.registers[LI::UploadData] == LI::Placeholder(slot, 2));
    CHECK(engine.front.Registers().size() == 4);
    // The split stops: the data port too is concretized (on the front only: SetRegister's caller sends nothing for it).
    const auto unrelated = Decode({Nop(true), Nop()});
    Context stop = Make(engine, unrelated, no_params);
    engine.front.ConcretizeAll(stop);
    CHECK(engine.reads == 1);
    CHECK(engine.registers[LI::UploadData] == 3);
    CHECK(engine.released == std::vector<Word>{slot});
}

TEST_CASE("ListIndirect front: an upload that is not linear or has lines reads the words back",
          "[gpu-written-list-indirect]") {
    for (const auto& [linear, lines] : {std::pair{false, 1U}, std::pair{true, 2U}}) {
        Engine engine;
        engine.LinearUpload(linear, lines);
        std::vector<Word> params;
        Carry(engine, kStore, {1, 2, 3}, params);
        bool concretized{};
        LI::ReadBack reason{};
        REQUIRE(RunCall(engine, kStore, params, concretized, reason));
        std::vector<Word> no_params;
        CHECK_FALSE(RunCall(engine, kUpload, no_params, concretized, reason));
        CHECK(concretized);
        CHECK(reason == LI::ReadBack::Upload);
        CHECK(engine.owed.empty());
        CHECK(engine.data_ram[0x11] == 2);
    }
    // The run's own emits count before the registers: an exec it sends makes the upload linear.
    Engine engine;
    engine.LinearUpload(false, 1);
    LI::TaggedRun run;
    run.emits = {{LI::UploadExec, 1, false}, {LI::UploadData, LI::Placeholder(1, 0), true}};
    CHECK_FALSE(LI::Places(run, engine.registers));
    run.emits[0] = {LI::UploadLineCount, 4, false};
    engine.LinearUpload(true, 1);
    CHECK(LI::Places(run, engine.registers) == LI::ReadBack::Upload);
}

TEST_CASE("ListIndirect front: the stored words reach the QMD grid as placeholders, and an upload reads them back",
          "[gpu-written-list-indirect]") {
    Engine engine;
    engine.LinearUpload(false, 1); // Not linear: the upload cannot take the words
    std::vector<Word> params;
    const Word slot = Carry(engine, kStore, {40, 2, 3}, params);
    bool concretized{};
    LI::ReadBack reason{};
    REQUIRE(RunCall(engine, kStore, params, concretized, reason));
    CHECK_FALSE(concretized);
    // The data RAM holds the placeholders; the front holds the slot for each word (the call's own hold is gone).
    CHECK(engine.data_ram[0x10] == LI::Placeholder(slot, 0));
    CHECK(engine.data_ram[0x12] == LI::Placeholder(slot, 2));
    CHECK(engine.slots->FrontHolds(slot) == 3);
    CHECK(engine.front.DataRamWords().size() == 3);
    CHECK_FALSE(engine.front.Pending());
    CHECK(engine.reads == 0);
    // 0xe76: no parameter, it reads the held words: tagged, they land in the grid registers.
    std::vector<Word> no_params;
    REQUIRE(RunCall(engine, kGrid, no_params, concretized, reason));
    CHECK(LI::GridSlot(engine.registers[LI::InlineQmdGridFirst], engine.registers[LI::InlineQmdGridFirst + 1],
                       engine.registers[LI::InlineQmdGridLast]) == slot);
    CHECK(engine.front.Registers().size() == 3);
    CHECK(engine.slots->FrontHolds(slot) == 6);
    CHECK(engine.reads == 0);
    CHECK(engine.released.empty());
    // 0xe7a: an inline upload takes the words: every carried word is read back, and the macro runs on the words.
    CHECK_FALSE(RunCall(engine, kUpload, no_params, concretized, reason));
    CHECK(concretized);
    CHECK(reason == LI::ReadBack::Upload);
    CHECK(engine.reads == 1);
    CHECK(engine.data_ram[0x10] == 40);
    CHECK(engine.data_ram[0x11] == 2);
    CHECK(engine.data_ram[0x12] == 3);
    CHECK(engine.registers[LI::InlineQmdGridFirst] == 40);
    CHECK(engine.set_registers.size() == 3);
    CHECK(engine.front.DataRamWords().empty());
    CHECK(engine.front.Registers().empty());
    CHECK_FALSE(engine.front.Busy());
    // The front let go once; with no other hold the slot is free again.
    CHECK(engine.released == std::vector<Word>{slot});
    CHECK_FALSE(engine.slots->Held(slot));
}

TEST_CASE("ListIndirect front: a call that computes with the words is refused before anything is carried",
          "[gpu-written-list-indirect]") {
    Engine engine;
    const auto slot = engine.slots->Acquire();
    REQUIRE(slot);
    std::vector<Word> none;
    LI::ReadBack refusal{};
    const auto prepare = [&](const std::vector<LI::MacroInstruction>& code) {
        Context context = Make(engine, code, none);
        return engine.front.PrepareCall(context, *slot, 1, refusal);
    };
    // p0 + 1 into the grid: an addition of a carried word.
    Ins add;
    add.l0 = {Add, 1, Load0, Imm, 1};
    CHECK_FALSE(prepare(Decode({add, EmitTo(LI::InlineQmdGridFirst, OutAlu0, 1), Nop()})));
    CHECK(refusal == LI::ReadBack::Escaped);
    CHECK_FALSE(engine.front.Busy());
    CHECK(engine.slots->FrontHolds(*slot) == 0);
    // A branch on a word.
    Ins branch;
    branch.l0 = {Beq, Zero, Load0, Zero, 2};
    CHECK_FALSE(prepare(Decode({branch, Nop(true), Nop()})));
    CHECK(refusal == LI::ReadBack::Escaped);
    // A word sent to a register the back does not take it from, and to an inline upload (owed words: not carried).
    CHECK_FALSE(prepare(Decode({EmitTo(0x130, OutLoad0), Nop()})));
    CHECK(refusal == LI::ReadBack::Sink);
    CHECK_FALSE(prepare(Decode({EmitTo(LI::UploadData, OutLoad0), Nop()})));
    CHECK(refusal == LI::ReadBack::Upload);
    // A call that fails runs the old way and fails there.
    Ins bad_store;
    bad_store.l0 = {DWrite, Zero, Imm, Load0, 0xc00};
    CHECK_FALSE(prepare(Decode({bad_store, Nop(true), Nop()})));
    CHECK(refusal == LI::ReadBack::Failed);
    CHECK(engine.slots->FrontHolds(*slot) == 0);
    // A move through x | 0 and a shift by 0 is still the word: carried, the front holds the slot for the call.
    Ins move;
    move.l0 = {Or, 1, Load0, Zero};
    Ins shift;
    shift.l0 = {Shl, 2, 1, Zero};
    CHECK(prepare(Decode({move, shift, EmitTo(LI::InlineQmdGridFirst, OutAlu0, 2), Nop()})));
    CHECK(engine.front.Pending());
    CHECK(engine.slots->FrontHolds(*slot) == 1);
}

TEST_CASE("ListIndirect front: a held word written over is let go; calls that cannot read held words run as before",
          "[gpu-written-list-indirect]") {
    Engine engine;
    std::vector<Word> params;
    const Word slot = Carry(engine, kStore, {7, 8, 9}, params);
    bool concretized{};
    LI::ReadBack reason{};
    REQUIRE(RunCall(engine, kStore, params, concretized, reason));
    // A macro that reads no data RAM word and no register: the caller runs it as before, nothing read back.
    const auto unrelated = Decode({Nop(true), Nop()});
    std::vector<Word> no_params;
    CHECK_FALSE(RunCall(engine, unrelated, no_params, concretized, reason));
    CHECK_FALSE(concretized);
    // An untagged write over one of them (a macro the front ran as before): the next tagged run lets it go.
    engine.data_ram[0x10] = 5;
    REQUIRE(RunCall(engine, kGrid, no_params, concretized, reason));
    CHECK(engine.registers[LI::InlineQmdGridFirst] == 5);
    CHECK(engine.registers[LI::InlineQmdGridFirst + 1] == LI::Placeholder(slot, 1));
    CHECK(engine.front.DataRamWords().size() == 2);
    CHECK(engine.front.Registers().size() == 2);
    CHECK(engine.slots->FrontHolds(slot) == 4);
    CHECK(engine.reads == 0);
    // The split stops: every carried word is read back.
    Context stop = Make(engine, unrelated, no_params);
    engine.front.ConcretizeAll(stop);
    CHECK(engine.reads == 1);
    CHECK(engine.registers[LI::InlineQmdGridFirst + 1] == 8);
    CHECK(engine.data_ram[0x12] == 9);
    CHECK(engine.released == std::vector<Word>{slot});
    CHECK_FALSE(engine.slots->Held(slot));
}

TEST_CASE("ListIndirect front: a prepared call that does not take its placeholders reads them back",
          "[gpu-written-list-indirect]") {
    Engine engine;
    std::vector<Word> params;
    const Word slot = Carry(engine, kStore, {11, 12, 13}, params);
    // One more parameter than prepared (a call that took a word before the entry).
    params.insert(params.begin(), 99);
    bool concretized{};
    LI::ReadBack reason{};
    CHECK_FALSE(RunCall(engine, kStore, params, concretized, reason));
    CHECK(concretized);
    CHECK(reason == LI::ReadBack::NotTaken);
    CHECK(params == std::vector<Word>{99, 11, 12, 13});
    CHECK(engine.released == std::vector<Word>{slot});
}

TEST_CASE("ListIndirect front: Places lets grid words and linear uploads take carried words, nothing else",
          "[gpu-written-list-indirect]") {
    const std::array<Word, 0x1000> no_registers{}; // No upload executed: not linear
    LI::TaggedRun run;
    run.emits = {{0x30, 5, false},
                 {LI::InlineQmdGridFirst, LI::Placeholder(1, 0), true},
                 {LI::InlineQmdGridLast, LI::Placeholder(1, 2), true},
                 {0x107, 0, false}};
    CHECK_FALSE(LI::Places(run, no_registers));
    run.emits.push_back({LI::UploadData, LI::Placeholder(1, 1), true});
    CHECK(LI::Places(run, no_registers) == LI::ReadBack::Upload);
    run.emits.back() = {LI::UploadData, 6, false};
    CHECK_FALSE(LI::Places(run, no_registers)); // Untagged upload data: the guest's own words
    run.emits.back() = {0xd3, LI::Placeholder(1, 1), true};
    CHECK(LI::Places(run, no_registers) == LI::ReadBack::Sink);
    run.emits.back() = {LI::MacroCodeFirst, 0, false};
    CHECK(LI::Places(run, no_registers) == LI::ReadBack::MacroCode);
}

TEST_CASE("ListIndirect RunTagged: on random macros, a run that ends is the interpreter's with the words in place",
          "[gpu-written-list-indirect]") {
    std::mt19937 rng(20261123);
    const auto pick = [&](auto&& list) { return list[rng() % std::size(list)]; };
    constexpr std::array<std::uint8_t, 30> ops{0, 0, 0, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18,
                                               19, 21, 22, 23, 24, 25, 29, 30, 31, 31};
    constexpr std::array<std::uint8_t, 11> sources{0, 1, 2, 3, 24, 24, 25, 26, 27, 28, 29};
    constexpr std::array<std::uint8_t, 6> dsts{0, 1, 2, 3, 24, 24};
    constexpr std::array<std::uint8_t, 10> outs{0, 0, 1, 2, 3, 4, 5, 6, 9, 10};
    constexpr std::array<std::uint16_t, 9> immediates{0, 1, 2, 3, 0x10d4, 0x6d, 0x154, 0x158, 0x2120};
    std::uint64_t done = 0, done_tagged = 0, escaped = 0, failed = 0;
    for (int trial = 0; trial < 6000; ++trial) {
        std::vector<Ins> code;
        Ins init_a, init_b;
        init_a.l0 = {Add, 0, Load0, Zero};
        init_a.l1 = {Add, 1, Load1, Zero};
        init_b.l0 = {Add, 2, Load0, Zero};
        init_b.l1 = {Add, 3, Load1, Zero};
        code.push_back(init_a);
        code.push_back(init_b);
        const int body = 2 + static_cast<int>(rng() % 8);
        for (int i = 0; i < body; ++i) {
            Ins ins;
            for (Lane* lane : {&ins.l0, &ins.l1}) {
                lane->op = pick(ops);
                lane->dst = pick(dsts);
                lane->a = pick(sources);
                lane->b = pick(sources);
                lane->imm = rng() % 2 == 0 ? pick(immediates) : static_cast<std::uint16_t>(rng() & 0xffff);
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
            }
            if (rng() % 10 == 0) { // a FIFO DMA load barrier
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
        const auto decoded = Decode(code);
        for (int run_index = 0; run_index < 3; ++run_index) {
            // Parameter k is word k % 3 of slot k / 3 when tagged; the data RAM words 0 to 3 hold carried words too.
            std::vector<Word> real(12), placeholders(12);
            std::vector<std::uint8_t> tagged(12);
            std::map<Word, Word> word_of;
            for (Word k = 0; k < real.size(); ++k) {
                real[k] = rng() % 3 == 0 ? static_cast<Word>(rng()) : static_cast<Word>(rng() % 4);
                tagged[k] = static_cast<std::uint8_t>(rng() % 3 == 0 ? 1 : 0);
                placeholders[k] = tagged[k] ? LI::Placeholder(k / 3, k % 3) : real[k];
                if (tagged[k]) {
                    word_of[placeholders[k]] = real[k];
                }
            }
            TuringMacroInterpreter interpreter;
            std::array<Word, 0xc00> held_ram{};
            std::array<bool, 0xc00> held_tagged{};
            for (Word i = 0; i < 16; ++i) {
                interpreter.dram[i] = rng() % 4;
                held_ram[i] = interpreter.dram[i];
            }
            for (Word i = 0; i < 4; ++i) {
                const Word placeholder = LI::Placeholder(100 + i, 0);
                held_ram[i] = placeholder;
                held_tagged[i] = true;
                word_of[placeholder] = interpreter.dram[i];
            }
            const auto initial_ram = interpreter.dram;
            std::array<Word, 0x1000> regs{};
            std::vector<std::pair<Word, Word>> emits;
            const auto result = interpreter.ExecuteDecoded(
                decoded, 0, real, [&](Word address) { return address < regs.size() ? regs[address] : 0U; },
                [&](Word method, Word value) {
                    if (method >= LI::FirstRefusedEmit) {
                        return false;
                    }
                    regs[method] = value;
                    emits.emplace_back(method, value);
                    return true;
                });
            LI::TaggedRun run;
            LI::RunTagged(
                decoded, 0, placeholders, tagged,
                [&](Word word) { return std::pair{held_ram[word], held_tagged[word]}; },
                [](Word) { return std::pair{0U, false}; }, run);
            const auto real_of = [&](const LI::TaggedWrite& write) {
                return write.tagged ? word_of.at(write.value) : write.value;
            };
            if (run.status == LI::TaggedRun::Outcome::Failed) {
                ++failed;
                CHECK_FALSE(result.success); // The same path: the same failure
                continue;
            }
            if (run.status == LI::TaggedRun::Outcome::Escaped) {
                ++escaped;
                continue;
            }
            ++done;
            REQUIRE(result.success);
            CHECK(result.consumed == run.consumed);
            REQUIRE(emits.size() == run.emits.size());
            bool any_tagged = false;
            for (std::size_t i = 0; i < emits.size(); ++i) {
                CHECK(emits[i].first == run.emits[i].address);
                CHECK(emits[i].second == real_of(run.emits[i]));
                any_tagged = any_tagged || run.emits[i].tagged;
            }
            auto expected_ram = initial_ram;
            for (const LI::TaggedWrite& store : run.data_ram) {
                expected_ram[store.address] = real_of(store);
                any_tagged = any_tagged || store.tagged;
            }
            CHECK(expected_ram == interpreter.dram);
            done_tagged += any_tagged ? 1 : 0;
        }
    }
    INFO("done " << done << " (with carried words written " << done_tagged << "), escaped " << escaped << ", failed "
                 << failed);
    CHECK(done > 500);
    CHECK(done_tagged > 100);
    CHECK(escaped > 500);
}

// The draw kind (DrawFront): the 3D call of a GPU-written entry of two words (Ocarina of Time's 0xe62).

namespace {

constexpr Word kDrawBegin = 0x586;
constexpr Word kDrawEnd = 0x585;

/// The shape of xFritchx c36d853's nx2_list_draw.h: draw.begin, the vertex count from the first parameter, the first
/// vertex from the second, draw.end.
const std::vector<LI::MacroInstruction> kDraw =
    Decode({EmitTo(kDrawBegin, OutAlu0, Zero, false), EmitTo(LI::DrawCountRegister, OutLoad0, Zero, false),
            EmitTo(LI::DrawFirstRegister, OutLoad0, Zero, false), EmitTo(kDrawEnd, OutAlu0), Nop()});

/// The engine around DrawFront, as Maxwell3D's front gives it.
struct DrawEngine {
    std::array<Word, 0xc00> data_ram{};
    std::array<Word, 0x1000> registers{};
    std::unique_ptr<LI::SlotTable> slots = std::make_unique<LI::SlotTable>();
    std::map<Word, std::array<Word, LI::SlotWords>> slot_words;
    std::vector<std::pair<Word, Word>> emitted;
    std::vector<Word> released;
    std::vector<std::pair<Word, Word>> set_registers;
    int reads{};
    LI::DrawFront front;
};

struct DrawContext {
    std::span<const LI::MacroInstruction> code;
    std::uint32_t start;
    std::span<const Word> data_ram;
    std::span<const Word> registers;
    LI::SlotTable& slot_table;
    DrawEngine& engine;

    void Emit(Word method, Word value) {
        engine.registers[method] = value;
        engine.emitted.emplace_back(method, value);
    }
    void Release(Word slot) {
        engine.released.push_back(slot);
        CHECK(slot_table.Release(slot));
    }
    void ReadSlots(std::span<const Word> read, std::span<Word> words) {
        ++engine.reads;
        REQUIRE(words.size() == read.size() * LI::SlotWords);
        for (std::size_t i = 0; i < read.size(); ++i) {
            const auto& slot = engine.slot_words.at(read[i]);
            std::copy(slot.begin(), slot.end(), words.begin() + static_cast<std::ptrdiff_t>(i * LI::SlotWords));
        }
    }
    void SetRegister(Word method, Word value) {
        engine.registers[method] = value;
        engine.set_registers.emplace_back(method, value);
    }
};

DrawContext MakeDraw(DrawEngine& engine, const std::vector<LI::MacroInstruction>& code) {
    return DrawContext{code, 0, engine.data_ram, engine.registers, *engine.slots, engine};
}

/// The DmaPusher's part for a draw entry: a new slot, the call prepared; the placeholders the entry is parsed as.
std::optional<Word> PrepareDraw(DrawEngine& engine, const std::vector<LI::MacroInstruction>& code,
                                std::array<Word, 2> words, LI::DrawWords& moved, LI::ReadBack& refusal) {
    const auto slot = engine.slots->Acquire();
    REQUIRE(slot);
    engine.slot_words[*slot] = {words[0], words[1], 0};
    DrawContext context = MakeDraw(engine, code);
    if (!engine.front.PrepareCall(context, *slot, moved, refusal)) {
        CHECK(engine.slots->Release(*slot)); // The DmaPusher lets go of a slot nothing was sent with
        return std::nullopt;
    }
    return *slot;
}

bool RunDraw(DrawEngine& engine, const std::vector<LI::MacroInstruction>& code, std::vector<Word>& params,
             bool& concretized, LI::ReadBack& reason) {
    DrawContext context = MakeDraw(engine, code);
    return engine.front.Run(context, std::span<Word>{params}, concretized, reason);
}

/// The macro's register read as Maxwell3D::FrontRunMacro answers it with carried draw words about.
Word ReadRegister(DrawEngine& engine, Word address) {
    if (engine.front.Holds(address, engine.registers[address])) {
        DrawContext context = MakeDraw(engine, kDraw);
        engine.front.ConcretizeAll(context);
    }
    return engine.registers[address];
}

} // Anonymous namespace

TEST_CASE("ListIndirect draw front: the draw macro moves the two words into the draw parameters as placeholders",
          "[gpu-written-list-indirect]") {
    DrawEngine engine;
    LI::DrawWords moved{9, 9};
    LI::ReadBack refusal{};
    const auto slot = PrepareDraw(engine, kDraw, {120, 36}, moved, refusal);
    REQUIRE(slot);
    CHECK(moved == LI::DrawWords{0, 1}); // Word 0 is the vertex count, word 1 the first vertex
    CHECK(engine.front.Pending());
    CHECK(engine.slots->FrontHolds(*slot) == 1);
    CHECK(engine.emitted.empty()); // The dry run sends nothing
    std::vector<Word> params{LI::Placeholder(*slot, 0), LI::Placeholder(*slot, 1)};
    bool concretized{};
    LI::ReadBack reason{};
    REQUIRE(RunDraw(engine, kDraw, params, concretized, reason));
    CHECK_FALSE(concretized);
    // The call's writes, in its order, with the placeholders where the words go.
    CHECK(engine.emitted == std::vector<std::pair<Word, Word>>{{kDrawBegin, 0},
                                                               {LI::DrawCountRegister, LI::Placeholder(*slot, 0)},
                                                               {LI::DrawFirstRegister, LI::Placeholder(*slot, 1)},
                                                               {kDrawEnd, 0}});
    CHECK(LI::DrawSlot(engine.registers[LI::DrawCountRegister], engine.registers[LI::DrawFirstRegister]) == slot);
    CHECK_FALSE(engine.front.Pending());
    CHECK(engine.front.Registers().size() == 2);
    CHECK(engine.slots->FrontHolds(*slot) == 2); // One a register; the call's own hold is gone
    CHECK(engine.released.empty());
    CHECK(engine.reads == 0);
}

TEST_CASE("ListIndirect draw front: the words in the other order give the other draw words",
          "[gpu-written-list-indirect]") {
    const auto swapped = Decode({EmitTo(LI::DrawFirstRegister, OutLoad0, Zero, false),
                                 EmitTo(LI::DrawCountRegister, OutLoad0, Zero, false), EmitTo(kDrawEnd, OutAlu0), Nop()});
    DrawEngine engine;
    LI::DrawWords moved{};
    LI::ReadBack refusal{};
    REQUIRE(PrepareDraw(engine, swapped, {1, 2}, moved, refusal));
    CHECK(moved == LI::DrawWords{1, 0});
}

TEST_CASE("ListIndirect draw front: a 3D call that does not only move both words into the draw is refused",
          "[gpu-written-list-indirect]") {
    DrawEngine engine;
    LI::DrawWords moved{};
    LI::ReadBack refusal{};
    const auto refused = [&](const std::vector<LI::MacroInstruction>& code) {
        return !PrepareDraw(engine, code, {3, 4}, moved, refusal).has_value();
    };
    // count + 1: an addition of a carried word.
    Ins add;
    add.l0 = {Add, 1, Load0, Imm, 1};
    CHECK(refused(Decode({add, EmitTo(LI::DrawCountRegister, OutAlu0, 1, false),
                          EmitTo(LI::DrawFirstRegister, OutLoad0), Nop()})));
    CHECK(refusal == LI::ReadBack::Escaped);
    // A word into another register.
    CHECK(refused(Decode({EmitTo(LI::DrawCountRegister, OutLoad0, Zero, false), EmitTo(0x130, OutLoad0), Nop()})));
    CHECK(refusal == LI::ReadBack::Sink);
    // A word into the data RAM as well as into the draw: a 3D call's data RAM never keeps one.
    Ins keep;
    keep.l0 = {Add, 1, Load0, Zero};
    Ins store;
    store.l0 = {DWrite, Zero, Imm, 1, 0x20};
    CHECK(refused(Decode({keep, store, EmitTo(LI::DrawCountRegister, OutAlu0, 1, false),
                          EmitTo(LI::DrawFirstRegister, OutLoad0), Nop()})));
    CHECK(refusal == LI::ReadBack::Sink);
    // Only the vertex count from the entry, the first vertex a constant: no draw command of the slot's words.
    CHECK(refused(Decode({EmitTo(LI::DrawCountRegister, OutLoad0, Zero, false), EmitTo(LI::DrawFirstRegister, OutAlu0),
                          Nop()})));
    CHECK(refusal == LI::ReadBack::Sink);
    // The shadow RAM mode or macro code, set by a call that carries words.
    CHECK(refused(Decode({EmitTo(LI::ShadowRamControl3D, OutAlu0, Zero, false),
                          EmitTo(LI::DrawCountRegister, OutLoad0, Zero, false), EmitTo(LI::DrawFirstRegister, OutLoad0),
                          Nop()})));
    CHECK(refusal == LI::ReadBack::ShadowMode);
    CHECK(refused(Decode({EmitTo(LI::MacroCodeFirst, OutAlu0, Zero, false),
                          EmitTo(LI::DrawCountRegister, OutLoad0, Zero, false), EmitTo(LI::DrawFirstRegister, OutLoad0),
                          Nop()})));
    CHECK(refusal == LI::ReadBack::MacroCode);
    // A branch on a word.
    Ins branch;
    branch.l0 = {Beq, Zero, Load0, Zero, 2};
    CHECK(refused(Decode({branch, Nop(true), Nop()})));
    CHECK(refusal == LI::ReadBack::Escaped);
    CHECK_FALSE(engine.front.Busy());
    CHECK(engine.emitted.empty());
    CHECK(engine.released.empty());
}

TEST_CASE("ListIndirect draw front: a macro that reads a held draw parameter gets the word; one written over is let go",
          "[gpu-written-list-indirect]") {
    DrawEngine engine;
    LI::DrawWords moved{};
    LI::ReadBack refusal{};
    const auto slot = PrepareDraw(engine, kDraw, {120, 36}, moved, refusal);
    REQUIRE(slot);
    std::vector<Word> params{LI::Placeholder(*slot, 0), LI::Placeholder(*slot, 1)};
    bool concretized{};
    LI::ReadBack reason{};
    REQUIRE(RunDraw(engine, kDraw, params, concretized, reason));
    // A register no word is in: nothing read back.
    CHECK(ReadRegister(engine, 0x130) == 0);
    CHECK(engine.reads == 0);
    // The vertex count: every held word is read back first and written as the register, on the front and the back.
    CHECK(ReadRegister(engine, LI::DrawCountRegister) == 120);
    CHECK(engine.reads == 1);
    CHECK(engine.registers[LI::DrawFirstRegister] == 36);
    CHECK(engine.set_registers.size() == 2);
    CHECK_FALSE(engine.front.Busy());
    CHECK(engine.released == std::vector<Word>{*slot});
    CHECK_FALSE(engine.slots->Held(*slot));

    // Another draw; a direct write over the first vertex, then the next carried draw: the old slot is let go.
    const auto second = PrepareDraw(engine, kDraw, {7, 8}, moved, refusal);
    REQUIRE(second);
    params = {LI::Placeholder(*second, 0), LI::Placeholder(*second, 1)};
    REQUIRE(RunDraw(engine, kDraw, params, concretized, reason));
    engine.registers[LI::DrawFirstRegister] = 5;
    CHECK_FALSE(engine.front.Holds(LI::DrawFirstRegister, 5));
    const auto third = PrepareDraw(engine, kDraw, {9, 10}, moved, refusal); // Prunes the first vertex's holder
    REQUIRE(third);
    CHECK(engine.slots->FrontHolds(*second) == 1);
    params = {LI::Placeholder(*third, 0), LI::Placeholder(*third, 1)};
    REQUIRE(RunDraw(engine, kDraw, params, concretized, reason));
    CHECK(engine.released == std::vector<Word>{*slot, *second}); // The count written over by the third
    CHECK(engine.slots->FrontHolds(*third) == 2);
    CHECK(engine.reads == 1);
}

TEST_CASE("ListIndirect draw front: a prepared call that does not take its placeholders reads them back",
          "[gpu-written-list-indirect]") {
    DrawEngine engine;
    LI::DrawWords moved{};
    LI::ReadBack refusal{};
    const auto slot = PrepareDraw(engine, kDraw, {11, 12}, moved, refusal);
    REQUIRE(slot);
    std::vector<Word> params{LI::Placeholder(*slot, 1), LI::Placeholder(*slot, 0)}; // Not in the entry's order
    bool concretized{};
    LI::ReadBack reason{};
    CHECK_FALSE(RunDraw(engine, kDraw, params, concretized, reason));
    CHECK(concretized);
    CHECK(reason == LI::ReadBack::NotTaken);
    CHECK(params == std::vector<Word>{12, 11});
    CHECK(engine.reads == 1);
    CHECK(engine.emitted.empty());
    CHECK_FALSE(engine.front.Busy());
    CHECK(engine.released == std::vector<Word>{*slot});
}

TEST_CASE("ListIndirect draw front: the placement rules for a 3D call's tagged run", "[gpu-written-list-indirect]") {
    LI::TaggedRun run;
    run.emits = {{kDrawBegin, 1, false},
                 {LI::DrawCountRegister, LI::Placeholder(3, 0), true},
                 {LI::DrawFirstRegister, LI::Placeholder(3, 1), true}};
    CHECK_FALSE(LI::DrawPlaces(run));
    CHECK(LI::PreparedDrawWords(run, 3) == LI::DrawWords{0, 1});
    CHECK_FALSE(LI::PreparedDrawWords(run, 4)); // Another slot's words
    // The last write of a parameter decides: a constant over the count leaves no command of the slot's words.
    run.emits.push_back({LI::DrawCountRegister, 10, false});
    CHECK_FALSE(LI::DrawPlaces(run));
    CHECK_FALSE(LI::PreparedDrawWords(run, 3));
    // Untagged writes elsewhere are the call's own; a tagged one is not where the back takes it from.
    run.emits = {{0x200, 1, false}, {0x201, LI::Placeholder(3, 0), true}};
    CHECK(LI::DrawPlaces(run) == LI::ReadBack::Sink);
}

// list_draw_on_back (docs/draw-path-plan.md 32.180): the draw kind under macro_on_back, refused only by a register a
// back-run call still owns.

TEST_CASE("ListIndirect draw front: OwnedByBack names the first back-owned register the call needs",
          "[gpu-written-list-indirect]") {
    VideoCommon::MacroOnBack::Ownership owner{0x1000};
    const std::vector<Word> reads{0x130};
    const std::vector<LI::TaggedWrite> writes{{kDrawBegin, 0, false},
                                              {LI::DrawCountRegister, LI::Placeholder(2, 0), true},
                                              {LI::DrawFirstRegister, LI::Placeholder(2, 1), true},
                                              {0x200, 7, false}};
    const auto owned = [&](bool writes_too) {
        return LI::OwnedByBack(owner, writes_too, std::span<const Word>{reads},
                               std::span<const LI::TaggedWrite>{writes});
    };
    // Nothing owned: both modes carry.
    CHECK_FALSE(owned(true));
    CHECK_FALSE(owned(false));
    // A register no read or write touches: still carried.
    owner.MarkBack(std::vector<Word>{0x300}, 0, 10);
    CHECK_FALSE(owned(true));
    CHECK_FALSE(owned(false));
    // A written register: refused by owner only (reads lets the front's write take it over).
    owner.MarkBack(std::vector<Word>{0x200}, 0, 11);
    CHECK(owned(true) == LI::OwnerRefusal::Write);
    CHECK_FALSE(owned(false));
    // A read register: refused by both.
    owner.MarkBack(std::vector<Word>{0x130}, 0, 12);
    CHECK(owned(true) == LI::OwnerRefusal::Read);
    CHECK(owned(false) == LI::OwnerRefusal::Read);
    // A draw parameter comes first under owner, whatever the call reads or writes.
    owner.MarkBack(std::vector<Word>{LI::DrawFirstRegister}, 0, 13);
    CHECK(owned(true) == LI::OwnerRefusal::DrawParameter);
    CHECK(owned(false) == LI::OwnerRefusal::Read);
    owner.TakeRegister(LI::DrawFirstRegister);
    owner.MarkBack(std::vector<Word>{LI::DrawCountRegister}, 0, 14);
    CHECK(owned(true) == LI::OwnerRefusal::DrawParameter);
    // Taken over by the front: nothing refuses again.
    for (const Word method : {Word{0x130}, Word{0x200}, Word{0x300}, LI::DrawCountRegister}) {
        owner.TakeRegister(method);
    }
    CHECK_FALSE(owned(true));
    CHECK_FALSE(owned(false));
}

TEST_CASE("ListIndirect draw front: a vetoed call holds and sends nothing; the veto sees the run's reads and writes",
          "[gpu-written-list-indirect]") {
    // A state read of 0x130 and of 0x131 after writing it (the call's own write: not a read of the front's copy),
    // then the draw.
    Ins read_130;
    read_130.l0 = {22, 1, Imm, Zero, 0x130};
    Ins read_131;
    read_131.l0 = {22, 2, Imm, Zero, 0x131};
    const auto code = Decode({EmitTo(0x131, OutImm0, Zero, false), read_130, read_131,
                              EmitTo(LI::DrawCountRegister, OutLoad0, Zero, false),
                              EmitTo(LI::DrawFirstRegister, OutLoad0, Zero, false), EmitTo(kDrawEnd, OutAlu0), Nop()});
    DrawEngine engine;
    engine.registers[0x130] = 5;
    const auto slot = engine.slots->Acquire();
    REQUIRE(slot);
    engine.slot_words[*slot] = {120, 36, 0};
    DrawContext context = MakeDraw(engine, code);
    std::vector<Word> seen_reads;
    std::vector<Word> seen_writes;
    bool refuse = true;
    const auto veto = [&](std::span<const Word> reads, std::span<const LI::TaggedWrite> writes) {
        seen_reads.assign(reads.begin(), reads.end());
        seen_writes.clear();
        for (const LI::TaggedWrite& write : writes) {
            seen_writes.push_back(write.address);
        }
        return refuse;
    };
    LI::DrawWords moved{9, 9};
    LI::ReadBack refusal = LI::ReadBack::Stop;
    CHECK_FALSE(engine.front.PrepareCall(context, *slot, moved, refusal, veto));
    CHECK(seen_reads == std::vector<Word>{0x130});
    CHECK(seen_writes == std::vector<Word>{0x131, LI::DrawCountRegister, LI::DrawFirstRegister, kDrawEnd});
    CHECK(refusal == LI::ReadBack::Stop); // Left as it was
    CHECK(moved == LI::DrawWords{9, 9});
    CHECK_FALSE(engine.front.Busy());
    CHECK(engine.slots->FrontHolds(*slot) == 0);
    CHECK(engine.emitted.empty());
    CHECK(engine.reads == 0);
    // Not vetoed: prepared as without a veto.
    refuse = false;
    REQUIRE(engine.front.PrepareCall(context, *slot, moved, refusal, veto));
    CHECK(moved == LI::DrawWords{0, 1});
    CHECK(engine.front.Pending());
    CHECK(engine.slots->FrontHolds(*slot) == 1);
    CHECK(engine.emitted.empty());
}

TEST_CASE("ListIndirect draw front: a veto is asked only for a call that would be carried",
          "[gpu-written-list-indirect]") {
    // count + 1: refused by the dry run before the veto.
    Ins add;
    add.l0 = {Add, 1, Load0, Imm, 1};
    const auto code = Decode({add, EmitTo(LI::DrawCountRegister, OutAlu0, 1, false),
                              EmitTo(LI::DrawFirstRegister, OutLoad0), Nop()});
    DrawEngine engine;
    const auto slot = engine.slots->Acquire();
    REQUIRE(slot);
    DrawContext context = MakeDraw(engine, code);
    int asked = 0;
    const auto veto = [&](std::span<const Word>, std::span<const LI::TaggedWrite>) {
        ++asked;
        return false;
    };
    LI::DrawWords moved{};
    LI::ReadBack refusal{};
    CHECK_FALSE(engine.front.PrepareCall(context, *slot, moved, refusal, veto));
    CHECK(refusal == LI::ReadBack::Escaped);
    CHECK(asked == 0);
}

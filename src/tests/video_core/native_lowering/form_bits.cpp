// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The unknown-bit check of the native lowering (lowering/dispatch.h FirstUnexplainedBit, called by LowerToMaxwellPass;
// native-shader-gaps.md S16.9 M4 to M6, S16.12, S16.13): a native instruction with a bit its opcode does not explain is
// refused, with a reason that names the bit and the form, in both barrier modes; the forms whose ISA row misses a bit
// they decode, and the opcodes without a row, explain exactly their own bits. Real words from the dump of
// native-lowering-diff (program and offset beside each). Builds with g++ -I src ... -lCatch2Main -lCatch2.
#include <array>
#include <string>
#include <tuple>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"

namespace {
using Shader::Ampere::BarrierMode;
using Shader::Ampere::Instruction;
using Shader::Ampere::LoweredProgram;

constexpr Instruction Exit{{0x0000794d, 0x00000000, 0x03800000, 0x000fea00}};

struct Form {
    const char* name;
    Instruction word;
    u32 bit;          // a bit the form used to ignore and its row does not know
    const char* row;  // the name the refusal uses
};

// One real word per form of S16.9 M4, and the bit that form ignored (the bit probe of run C, S16.13).
const std::array<Form, 16> Forms{{
    {"ALD", {{0xff047321, 0x000100ff, 0x00000000, 0x000fe800}}, 78, "ALd"},    // 114ecc5b00 rejected_at_3400 @cd0
    {"AST", {{0xff007322, 0x0000b00c, 0x000008ff, 0x000fe800}}, 78, "ASt"},    // 1158e6c800 rejected_at_43a0 @4390
    {"IPA", {{0x000c7326, 0x000000ff, 0x000e0034, 0x000ea200}}, 80, "Ipa"},    // 114c105300 stage4 @450
    {"LDC", {{0x361c7b82, 0x00c00000, 0x00000a00, 0x000f3000}}, 59, "Ldc"},    // 114d369d00 stage4 @3420
    {"VOTEU", {{0x003f7886, 0x00000000, 0x00800100, 0x000fe200}}, 24, "Vote"}, // 114be7a600 stage4 @12b0
    {"EXIT", {{0x0000394d, 0x00000000, 0x03800000, 0x000fea00}}, 40, "Exit"},  // 114992d600 stage0 @6c20
    {"TEX", {{0x522c7b60, 0x30801051, 0x001e0f06, 0x100f4200}}, 80, "Tex"},    // 114d14e800 stage4 @230
    {"FADD", {{0x19187221, 0x00000018, 0x00010100, 0x000fe200}}, 76, "FAdd"},  // 114be7a600 stage4 @3d40
    {"SEL", {{0x02027207, 0x000000ff, 0x06000000, 0x000fe400}}, 64, "Sel"},    // 114cd99500 stage4 @80
    {"FSEL", {{0x10107208, 0x00000017, 0x00000000, 0x000fe400}}, 64, "FSEL"},  // 1151502400 stage4 @8cd0
    {"LEA", {{0x20227211, 0x00000021, 0x078e20ff, 0x000fe200}}, 84, "Lea/LeaX"}, // Bananza 291e6b0b00 stage4 @2190
    {"LOP3", {{0x17177c12, 0x00000006, 0x0f8ec0ff, 0x001fcc00}}, 84, "Lop3"},  // 114993c300 stage0 @2740
    {"IMAD", {{0x40407624, 0x00c25200, 0x078e0227, 0x000fca00}}, 59, "IMad"},  // 1150ee8400 stage4 @1ef0
    {"FLO", {{0x00077300, 0x00000007, 0x000e0400, 0x002e2400}}, 24, "Flo"},    // 114996d600 stage0 @6b30
    {"POPC", {{0x00127309, 0x00000011, 0x00000000, 0x000e6200}}, 24, "PopC"},  // 114993c300 stage0 @4470
    {"ISETP", {{0x3200720c, 0x000000ff, 0x03f05070, 0x000fe200}}, 80, "ISetP"}, // 114d8dd400 stage4 @3550
}};

Instruction Flip(Instruction word, u32 bit) {
    word.words[bit / 32] ^= 1U << (bit % 32);
    return word;
}

LoweredProgram LowerOne(const Instruction& word, bool geometry = false) {
    const std::array code{word, Exit};
    return Shader::Ampere::LowerToMaxwell(code, {}, true, geometry);
}

std::string BitReason(u32 bit, const char* row) {
    return "native bit " + std::to_string(bit) + " not known for " + row;
}

// S15.22 form D (native_shader.cpp FormDProgram): refused by the token mode at the BREAK, lowered by the NoOp mode.
std::vector<Instruction> FormDProgram() {
    return {{{0x00007945, 9 * 16 - 16, 0x03800000, 0}},  // 0 BSSY B0, join 9
            {{0x00017945, 7 * 16 - 32, 0x03800000, 0}},  // 1 BSSY B1, join 7
            {{0x00027945, 6 * 16 - 48, 0x03800000, 0}},  // 2 BSSY B2, join 6
            {{0x00020942, 0, 0x03800000, 0}},            // 3 @P0 BREAK B2
            {{0x00000947, 3 * 16, 0x03800000, 0}},       // 4 @P0 BRA to 8
            {{0x00027941, 0, 0x03800000, 0}},            // 5 BSYNC B2
            {{0x00017941, 0, 0x03800000, 0}},            // 6 BSYNC B1
            {{0x00087802, 9, 0xf00, 0}},                 // 7 MOV R8 = 9
            {{0x00007941, 0, 0x03800000, 0}},            // 8 BSYNC B0
            Exit};                                       // 9 EXIT
}
} // namespace

TEST_CASE("Native lowering refuses a bit the form's ISA row does not know, naming it", "[native-lowering]") {
    const Form& form = Forms[GENERATE(Catch::Generators::range(size_t{0}, Forms.size()))];
    INFO(form.name);
    const auto control = LowerOne(form.word);
    INFO("control error: " << control.error);
    REQUIRE(control);
    const auto flipped = LowerOne(Flip(form.word, form.bit));
    REQUIRE_FALSE(flipped);
    REQUIRE(flipped.error == BitReason(form.bit, form.row));
    REQUIRE(flipped.error_offset == 0);
}

TEST_CASE("Native lowering refuses the never-set bits 96 to 104 of every form", "[native-lowering]") {
    // S16.9 M5: no form decodes the bits between the operands and the scheduling word.
    const Form& form = Forms[GENERATE(Catch::Generators::range(size_t{0}, Forms.size()))];
    const u32 bit = GENERATE(96U, 100U, 104U);
    INFO(form.name << " bit " << bit);
    const auto flipped = LowerOne(Flip(form.word, bit));
    REQUIRE_FALSE(flipped);
    REQUIRE(flipped.error == BitReason(bit, form.row));
}

TEST_CASE("Native lowering applies the form check in the barrier NoOp mode too", "[native-lowering]") {
    // S16.9 M6: the NoOp mode used to read only the token of BSSY, BSYNC and BREAK.
    const auto input = FormDProgram();
    const auto noop = Shader::Ampere::LowerToMaxwellPass(input, {}, false, false, 0, 216, BarrierMode::NoOp);
    INFO("control error: " << noop.error);
    REQUIRE(noop);
    // index, bit: BSSY 64 (word 2 outside the second condition), BREAK 40, BSYNC 20 (beside the token).
    const auto [index, bit, row] = GENERATE(std::tuple{size_t{1}, 64U, "BSSy"}, std::tuple{size_t{3}, 40U, "Break"},
                                            std::tuple{size_t{5}, 20U, "BSync"});
    auto changed = input;
    changed[index] = Flip(changed[index], bit);
    const auto refused = Shader::Ampere::LowerToMaxwellPass(changed, {}, false, false, 0, 216, BarrierMode::NoOp);
    REQUIRE_FALSE(refused);
    REQUIRE(refused.error == BitReason(bit, row));
    REQUIRE(refused.error_offset == index * sizeof(Instruction));
    // Through the fallback: the token mode refuses the bit first, which is not one of the refusals that open NoOp.
    const auto fallback = Shader::Ampere::LowerToMaxwell(changed, {}, false, false, 0, true);
    REQUIRE_FALSE(fallback);
    REQUIRE(fallback.error == BitReason(bit, row));
}

TEST_CASE("Native lowering takes the TLD4 half-result bit its ISA row does not know", "[native-lowering]") {
    // 0xb63 bit 79 (Maxwell TLD4 .F16) is decoded by LowerTextureGather; dispatch.h declares it beside the entry.
    // 114fdb8700 stage4 @4b0, with bit 79 set: the bit probe found the form lowers it as a half-result gather.
    const Instruction gather{{0x06067b63, 0x30801c07, 0x001e0d0b, 0x000f4200}};
    REQUIRE(LowerOne(gather));
    const auto half = LowerOne(Flip(gather, 79));
    INFO("error: " << half.error);
    REQUIRE(half);
    REQUIRE(half.instructions != LowerOne(gather).instructions);
}

TEST_CASE("Native lowering takes the DEPBAR and HFMA2 bits their ISA rows do not know", "[native-lowering]") {
    // Forms of the Fire Emblem work (0b1ba0db) that no program of the zip has, declared beside their entries:
    // DEPBAR.LE SB0, 0x0, {1,2,3} (the scoreboard list, 32-37) and HFMA2.RELU under !P0 (the predicate's negation, 90).
    REQUIRE(LowerOne(Instruction{{0x0000791a, 0x800e, 0, 0}}));
    const Instruction relu{{0x08047831, 0x3c003c00, 0x0400800b, 0}}; // R4 = max(R8 * 1.0 + 1.0, 0) unless P0
    const auto lowered = LowerOne(relu);
    INFO("error: " << lowered.error);
    REQUIRE(lowered);
}

TEST_CASE("Native lowering refuses the IADD3 constant-buffer bits 92 to 95 its row does not know", "[native-lowering]") {
    // 0xa10: bits 92-95 only chose the general path, which ignored them (S16.13, never set in the zip).
    const Instruction add{{0x64207a10, 0x00c25400, 0x07ffe066, 0x010fc800}}; // 114faffe00 stage4 @39f0
    REQUIRE(LowerOne(add));
    const u32 bit = GENERATE(92U, 93U, 94U, 95U);
    const auto refused = LowerOne(Flip(add, bit));
    REQUIRE_FALSE(refused);
    REQUIRE(refused.error == BitReason(bit, "IAdd3/IAdd3X"));
}

TEST_CASE("Native lowering checks the opcodes without an ISA row against their own masks", "[native-lowering]") {
    // CSMTEST (Kirby Air Riders 11cc243400@100): bits 91-95 and 96-104 were never read by the form.
    const Instruction csm_test{{0x0000780d, 0x80000000, 0x03f06000, 0}};
    REQUIRE(LowerOne(csm_test));
    for (const u32 bit : {91U, 95U, 97U}) {
        const auto refused = LowerOne(Flip(csm_test, bit));
        REQUIRE_FALSE(refused);
        REQUIRE(refused.error == BitReason(bit, "CSMTEST (no ISA row)"));
    }
    // The geometry exit pair (Eglantine words): 0x957 now refuses what 0x357 always did.
    const Instruction exit_finish{{0x03007957, 0, 0, 0}};
    REQUIRE(LowerOne(exit_finish, true));
    for (const u32 bit : {16U, 40U, 64U}) {
        const auto refused = LowerOne(Flip(exit_finish, bit), true);
        REQUIRE_FALSE(refused);
        REQUIRE(refused.error == BitReason(bit, "geometry exit finish (no ISA row)"));
    }
}

namespace {
std::string ModelReason(u32 bit, const char* form) {
    return "native bit " + std::to_string(bit) + " not modelled by " + form;
}
std::string CanonicalReason(u32 offset, const char* form) {
    return "native field at " + std::to_string(offset) + " not canonical for " + form;
}
Instruction WithField(Instruction word, u32 offset, u32 count, u32 value) {
    for (u32 bit = 0; bit < count; ++bit) {
        const u32 at = offset + bit;
        word.words[at / 32] = (word.words[at / 32] & ~(1U << (at % 32))) | (((value >> bit) & 1U) << (at % 32));
    }
    return word;
}
} // namespace

TEST_CASE("Native lowering refuses ISETP and FSETP bits their declared forms do not model", "[native-lowering]") {
    // lowering/predicate.h: 62-63 and the constant form's 32-37 are not read; 68-71 is PT outside .EX; 91 is set in
    // the uniform forms. Real words: ISETP 114d8dd400 stage4 @3550, ISETP constant 114997d000 stage0 @170,
    // ISETP.EX uniform 114cd99500 stage4 @7f0 (low predicate P1), FSETP uniform 117632f000 stage4 @1a50.
    const Instruction isetp{{0x3200720c, 0x000000ff, 0x03f05070, 0x000fe200}};
    const Instruction isetp_constant{{0x0a007a0c, 0x00c1b000, 0x03f06070, 0x000fda00}};
    const Instruction isetp_ex_uniform{{0xff007c0c, 0x00000007, 0x0bf25110, 0x000fc800}};
    const Instruction fsetp_uniform{{0x38007c0b, 0x00000009, 0x0bf3e000, 0x000fe200}};
    for (const Instruction& word : {isetp, isetp_constant, isetp_ex_uniform, fsetp_uniform}) REQUIRE(LowerOne(word));

    REQUIRE(LowerOne(Flip(isetp, 62)).error == ModelReason(62, "ISETP"));
    REQUIRE(LowerOne(Flip(isetp, 63)).error == ModelReason(63, "ISETP"));
    REQUIRE(LowerOne(WithField(isetp, 68, 4, 0)).error == CanonicalReason(68, "ISETP"));  // P0 outside .EX
    REQUIRE(LowerOne(WithField(isetp, 68, 4, 15)).error == CanonicalReason(68, "ISETP")); // !PT outside .EX
    REQUIRE(LowerOne(Flip(isetp_constant, 32)).error == ModelReason(32, "ISETP"));
    REQUIRE(LowerOne(Flip(isetp_constant, 62)).error == ModelReason(62, "ISETP"));
    // .EX reads its low predicate, any value; the uniform-source flag stays canonical.
    REQUIRE(LowerOne(WithField(isetp_ex_uniform, 68, 4, 2)));
    REQUIRE(LowerOne(Flip(isetp_ex_uniform, 62)).error == ModelReason(62, "ISETP.EX"));
    REQUIRE(LowerOne(Flip(isetp_ex_uniform, 91)).error == CanonicalReason(91, "ISETP.EX"));
    REQUIRE(LowerOne(Flip(fsetp_uniform, 91)).error == CanonicalReason(91, "FSETP (uniform)"));
}

TEST_CASE("Native lowering refuses FLO, POPC and constant MOV bits their declared forms do not model", "[native-lowering]") {
    // lowering/bits.h: 62 (an ALU source's abs) is not read by FLO and POPC, 32-37 not by MOV through a constant
    // buffer, and the uniform FLO's 91 is canonical. Real words: FLO 114996d600 stage0 @6b30, POPC 114993c300 stage0
    // @4470, FLO uniform 114992d600 stage0 @1750, POPC uniform 114993c300 stage0 @4400, MOV 114c0da800 stage4 @1460.
    const Instruction flo{{0x00077300, 0x00000007, 0x000e0400, 0x002e2400}};
    const Instruction popc{{0x00127309, 0x00000011, 0x00000000, 0x000e6200}};
    const Instruction flo_uniform{{0x00147d00, 0x00000006, 0x080e0000, 0x000e2200}};
    const Instruction popc_uniform{{0x000d7d09, 0x00000006, 0x08000000, 0x000ee200}};
    const Instruction move_constant{{0x003a0a02, 0x0140d200, 0x00000f00, 0x000fc600}};
    for (const Instruction& word : {flo, popc, flo_uniform, popc_uniform, move_constant}) REQUIRE(LowerOne(word));
    REQUIRE(LowerOne(Flip(flo, 62)).error == ModelReason(62, "FLO"));
    REQUIRE(LowerOne(Flip(popc, 62)).error == ModelReason(62, "POPC"));
    REQUIRE(LowerOne(Flip(flo_uniform, 62)).error == ModelReason(62, "FLO (uniform)"));
    REQUIRE(LowerOne(Flip(flo_uniform, 91)).error == CanonicalReason(91, "FLO (uniform)"));
    REQUIRE(LowerOne(Flip(popc_uniform, 62)).error == ModelReason(62, "POPC (uniform)"));
    for (const u32 bit : {32U, 37U}) REQUIRE(LowerOne(Flip(move_constant, bit)).error == ModelReason(bit, "MOV (constant)"));
}

TEST_CASE("Native lowering ignores the IMAD sign by declaration and refuses the constant bits it does not read", "[native-lowering]") {
    // lowering/multiply.h: bit 73 (signed product) is a don't-care field of the 32-bit IMAD forms; 0x624 does not read
    // 62-63 (abs/neg of the constant operand, S16.9 M4) nor 32-37. Real word: 1150ee8400 stage4 @1ef0 (73 set).
    const Instruction imad{{0x40407624, 0x00c25200, 0x078e0227, 0x000fca00}};
    const auto lowered = LowerOne(imad);
    REQUIRE(lowered);
    const auto unsigned_product = LowerOne(Flip(imad, 73));
    REQUIRE(unsigned_product);
    REQUIRE(unsigned_product.instructions == lowered.instructions);
    for (const u32 bit : {62U, 63U, 32U}) REQUIRE(LowerOne(Flip(imad, bit)).error == ModelReason(bit, "IMAD"));
}

TEST_CASE("Native lowering refuses FADD and FMUL bits their declared forms do not model", "[native-lowering]") {
    // lowering/float.h: neither reads the C register field (64-71) nor its abs/neg (74-75); the constant forms do not
    // read 32-37. Real words: FADD 114be7a600 stage4 @3d40, FADD constant 114992d600 stage0 @48f0, FADD uniform
    // 114ef75a00 stage4 @2660, FMUL 114993c300 stage0 @14b0.
    const Form forms[] = {
        {"FADD", {{0x19187221, 0x00000018, 0x00010100, 0x000fe200}}, 64, "FADD"},
        {"FADD constant", {{0x0c057621, 0x80c14300, 0x00010000, 0x000fc600}}, 32, "FADD"},
        {"FADD uniform", {{0x0d117e21, 0x80000008, 0x08010100, 0x000fe200}}, 74, "FADD"},
        {"FMUL", {{0x18187220, 0x00000015, 0x00410000, 0x000fe200}}, 75, "FMUL"},
    };
    for (const Form& form : forms) {
        INFO(form.name);
        REQUIRE(LowerOne(form.word));
        REQUIRE(LowerOne(Flip(form.word, form.bit)).error == ModelReason(form.bit, form.row));
        REQUIRE(LowerOne(Flip(form.word, 71)).error == ModelReason(71, form.row));
    }
}

TEST_CASE("Native lowering refuses SEL, LEA and LOP3 bits their declared forms do not model", "[native-lowering]") {
    // lowering/integer.h. Real words: SEL 114cd99500 stage4 @80, LEA (Bananza) 291e6b0b00 stage4 @2190, LOP3 uniform
    // 114993c300 stage0 @2740.
    const Instruction select{{0x02027207, 0x000000ff, 0x06000000, 0x000fe400}};
    const Instruction lea{{0x20227211, 0x00000021, 0x078e20ff, 0x000fe200}};
    const Instruction logic_uniform{{0x17177c12, 0x00000006, 0x0f8ec0ff, 0x001fcc00}};
    for (const Instruction& word : {select, lea, logic_uniform}) REQUIRE(LowerOne(word));
    for (const u32 bit : {62U, 72U, 73U}) REQUIRE(LowerOne(Flip(select, bit)).error == ModelReason(bit, "SEL"));
    // The plain LEA does not read Rc, the sign or the carry-in: Rc RZ and the carry-in !PT are canonical.
    REQUIRE(LowerOne(Flip(lea, 73)).error == ModelReason(73, "LEA"));
    REQUIRE(LowerOne(WithField(lea, 64, 8, 5)).error == CanonicalReason(64, "LEA"));
    REQUIRE(LowerOne(WithField(lea, 87, 4, 7)).error == CanonicalReason(87, "LEA"));
    REQUIRE(LowerOne(Flip(logic_uniform, 62)).error == ModelReason(62, "LOP3 (uniform)"));
    REQUIRE(LowerOne(Flip(logic_uniform, 91)).error == CanonicalReason(91, "LOP3 (uniform)"));
}

TEST_CASE("Native lowering ignores the texture cache eviction priority by declaration", "[native-lowering]") {
    // lowering/texture_sample.h and texture_fetch.h: 84-86 is a don't-care field of TEX, TLD4 and TLD (the zip sets
    // 84). Real words: TEX 114d14e800 stage4 @230 (84 set), TLD4 114fdb8700 stage4 @4b0.
    const Instruction tex{{0x522c7b60, 0x30801051, 0x001e0f06, 0x100f4200}};
    const Instruction gather{{0x06067b63, 0x30801c07, 0x001e0d0b, 0x000f4200}};
    for (const Instruction& word : {tex, gather}) {
        const auto lowered = LowerOne(word);
        REQUIRE(lowered);
        for (const u32 bit : {84U, 85U, 86U}) {
            const auto other = LowerOne(Flip(word, bit));
            INFO("bit " << bit << ": " << other.error);
            REQUIRE(other);
            REQUIRE(other.instructions == lowered.instructions);
        }
    }
}

TEST_CASE("Native lowering ignores the DEPBAR count and the LDL eviction priority by declaration", "[native-lowering]") {
    // lowering/memory.h. Real words: DEPBAR 1154c9a000 stage4 @c50 (count 18), LDL 115ac49100 stage4 @4840 (84, 85 set).
    const Instruction wait{{0x0000791a, 0x0000d480, 0x00000000, 0x000fc800}};
    const Instruction local_load{{0xff007983, 0x00000400, 0x00300800, 0x000f2200}};
    const auto waited = LowerOne(wait);
    REQUIRE(waited);
    for (const u32 bit : {38U, 40U, 43U}) REQUIRE(LowerOne(Flip(wait, bit)).instructions == waited.instructions);
    const auto loaded = LowerOne(local_load);
    REQUIRE(loaded);
    const auto other_priority = LowerOne(Flip(local_load, 85));
    REQUIRE(other_priority);
    REQUIRE(other_priority.instructions == loaded.instructions);
    // The form still accepts only its two word-2 values: the don't-care field does not widen it.
    REQUIRE(LowerOne(Flip(local_load, 86)).error == "native local scalar spill mode");
}

// Policy native_form_bits (native-shader-gaps.md S16.14): FormBitsMode::Refuse is the behaviour above; FormBitsMode::Warn
// lowers a flagged instruction as if the check had passed (as before it existed) and reports it. The flagged words below
// differ from a real word of the zip only in a bit or field their form does not read (the bit probe of run C, S16.13),
// so the words before the check are those of the real word: Warn must give exactly them, with one note.
namespace {
using Shader::Ampere::FormBitsMode;

LoweredProgram LowerOneIn(const Instruction& word, FormBitsMode mode) {
    const std::array code{word, Exit};
    return Shader::Ampere::LowerToMaxwell(code, {}, true, false, 0, false, mode);
}

/// Every member but the form-bits report equal (the binding stops compiling when LoweredProgram changes shape).
bool SameExceptReport(const LoweredProgram& x, const LoweredProgram& y) {
    const auto& [a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a_count, a_notes] = x;
    const auto& [b0, b1, b2, b3, b4, b5, b6, b7, b8, b9, b10, b11, b_count, b_notes] = y;
    return a0 == b0 && a1 == b1 && a2 == b2 && a3 == b3 && a4 == b4 && a5 == b5 && a6 == b6 && a7 == b7 && a8 == b8 &&
           a9 == b9 && a10 == b10 && a11 == b11;
}

struct Flagged {
    const char* what;
    Instruction real;    // the real word of the zip, accepted in both modes
    Instruction flagged; // the same word with a bit or field its form does not model
    std::string reason;  // the refusal of the Refuse mode
};

std::vector<Flagged> FlaggedWords() {
    const Instruction ald = Forms[0].word, fadd = Forms[7].word, exit = Forms[5].word;
    const Instruction isetp{{0x3200720c, 0x000000ff, 0x03f05070, 0x000fe200}};
    const Instruction flo{{0x00077300, 0x00000007, 0x000e0400, 0x002e2400}};
    const Instruction move_constant{{0x003a0a02, 0x0140d200, 0x00000f00, 0x000fc600}};
    const Instruction fsetp_uniform{{0x38007c0b, 0x00000009, 0x0bf3e000, 0x000fe200}};
    return {
        {"unknown bit, ALD", ald, Flip(ald, 78), BitReason(78, "ALd")},
        {"unknown bit, FADD", fadd, Flip(fadd, 76), BitReason(76, "FAdd")},
        {"unknown bit, EXIT", exit, Flip(exit, 40), BitReason(40, "Exit")},
        {"unknown bit 100, FADD", fadd, Flip(fadd, 100), BitReason(100, "FAdd")},
        {"not modelled, ISETP", isetp, Flip(isetp, 62), ModelReason(62, "ISETP")},
        {"not modelled, FLO", flo, Flip(flo, 62), ModelReason(62, "FLO")},
        {"not modelled, MOV constant", move_constant, Flip(move_constant, 32), ModelReason(32, "MOV (constant)")},
        {"not canonical, ISETP P0", isetp, WithField(isetp, 68, 4, 0), CanonicalReason(68, "ISETP")},
        {"not canonical, FSETP uniform", fsetp_uniform, Flip(fsetp_uniform, 91), CanonicalReason(91, "FSETP (uniform)")},
    };
}
} // namespace

TEST_CASE("Native lowering in the form-bits Warn mode lowers a flagged instruction as before the check and reports it",
          "[native-lowering]") {
    for (const Flagged& c : FlaggedWords()) {
        INFO(c.what);
        const auto real_refuse = LowerOneIn(c.real, FormBitsMode::Refuse);
        const auto real_warn = LowerOneIn(c.real, FormBitsMode::Warn);
        REQUIRE(real_refuse);
        REQUIRE(SameExceptReport(real_warn, real_refuse));
        REQUIRE(real_warn.form_bit_anomalies == 0);
        REQUIRE(real_warn.form_bit_notes.empty());

        const auto refused = LowerOneIn(c.flagged, FormBitsMode::Refuse);
        REQUIRE_FALSE(refused);
        REQUIRE(refused.error == c.reason);
        REQUIRE(refused.error_offset == 0);
        REQUIRE(refused.form_bit_anomalies == 0);
        REQUIRE(refused.form_bit_notes.empty());

        const auto warned = LowerOneIn(c.flagged, FormBitsMode::Warn);
        INFO("warn error: " << warned.error);
        REQUIRE(warned);
        REQUIRE(SameExceptReport(warned, real_refuse));
        REQUIRE(warned.form_bit_anomalies == 1);
        REQUIRE(warned.form_bit_notes.size() == 1);
        const auto& note = warned.form_bit_notes.front();
        REQUIRE(note.offset == 0);
        REQUIRE(note.opcode == c.flagged.Bits(0, 12));
        REQUIRE(note.words == c.flagged.words);
        REQUIRE(note.reason == c.reason);
    }
}

TEST_CASE("Native lowering in the form-bits Warn mode counts every flagged instruction and keeps the first notes",
          "[native-lowering]") {
    // Six flagged FADDs (bit 76, unknown to the row) and one real one between them, then EXIT.
    const Instruction fadd = Forms[7].word;
    std::vector<Instruction> code(7, Flip(fadd, 76));
    code[3] = fadd;
    code.push_back(Exit);
    std::vector<Instruction> real(7, fadd);
    real.push_back(Exit);
    const auto expected = Shader::Ampere::LowerToMaxwell(real, {}, true, false, 0, false, FormBitsMode::Refuse);
    REQUIRE(expected);
    const auto warned = Shader::Ampere::LowerToMaxwell(code, {}, true, false, 0, false, FormBitsMode::Warn);
    REQUIRE(warned);
    REQUIRE(SameExceptReport(warned, expected));
    REQUIRE(warned.form_bit_anomalies == 6);
    REQUIRE(warned.form_bit_notes.size() == Shader::Ampere::MaxFormBitNotes);
    const std::array offsets{0U, 16U, 32U, 64U}; // instruction 3 is the real word
    for (size_t i = 0; i < offsets.size(); ++i) REQUIRE(warned.form_bit_notes[i].offset == offsets[i]);
    const std::string described = Shader::Ampere::DescribeFormBitNotes(warned);
    INFO(described);
    REQUIRE(described.starts_with("instruction 0 opcode 0x221 [19187221 00000018 00011100 000fe200]: " +
                                  BitReason(76, "FAdd") + "; instruction 0x10 opcode 0x221 "));
    REQUIRE(described.ends_with("; and 2 more"));
    REQUIRE(Shader::Ampere::DescribeFormBitNotes(expected).empty());
    // The Refuse mode stops at the first one.
    const auto refused = Shader::Ampere::LowerToMaxwell(code, {}, true, false, 0, false, FormBitsMode::Refuse);
    REQUIRE_FALSE(refused);
    REQUIRE(refused.error_offset == 0);
}

TEST_CASE("Native lowering in the form-bits Warn mode reports through the barrier NoOp fallback", "[native-lowering]") {
    // S15.22 form D, refused by the token mode at the BREAK, with its BSYNC B2 carrying bit 20 (unknown to the row).
    auto input = FormDProgram();
    const auto expected = Shader::Ampere::LowerToMaxwell(input, {}, false, false, 0, true, FormBitsMode::Refuse);
    REQUIRE(expected);
    REQUIRE(expected.barrier_mode == BarrierMode::NoOp);
    input[5] = Flip(input[5], 20);
    const auto warned = Shader::Ampere::LowerToMaxwell(input, {}, false, false, 0, true, FormBitsMode::Warn);
    INFO("warn error: " << warned.error);
    REQUIRE(warned);
    REQUIRE(SameExceptReport(warned, expected));
    REQUIRE(warned.form_bit_anomalies == 1);
    REQUIRE(warned.form_bit_notes.front().offset == 5 * sizeof(Instruction));
    REQUIRE(warned.form_bit_notes.front().reason == BitReason(20, "BSync"));
}

TEST_CASE("Native lowering refuses FFMA and I2FP bits their declared forms do not model", "[native-lowering]") {
    // lowering/float.h (S16.9 M12): the uniform FFMA and I2FP forms hold the uniform-source flag (91) canonical; the
    // constant forms do not read 32-37 and I2FP no source abs/neg (62-63). Real words: FFMA uniform 11510d2700 stage4
    // @7090, FFMA uniform C 117632f000 stage4 @2280, FFMA constant C 114be7a600 stage4 @6280, FFMA constant
    // 114992d600 stage0 @1bf0, I2FP 114993c300 stage0 @680, I2FP constant 114c0aa000 stage4 @41c0, I2FP uniform
    // 11482d9200 rejected_at_3c0 @ce0.
    const Instruction fma_uniform{{0x00007c23, 0x0000000f, 0x08010001, 0}};
    const Instruction fma_uniform_c{{0x250c7e23, 0x0000000a, 0x08010026, 0}};
    const Instruction fma_constant_c{{0x0c057623, 0x01812d00, 0x00010000, 0}};
    const Instruction fma_constant{{0x0a187a23, 0x00c02200, 0x00010115, 0}};
    const Instruction to_float{{0x00197245, 0x00000018, 0x00201400, 0}};
    const Instruction to_float_constant{{0x00167a45, 0x00c25000, 0x00201400, 0}};
    const Instruction to_float_uniform{{0x00067c45, 0x00000004, 0x08201000, 0}};
    for (const Instruction& word : {fma_uniform, fma_uniform_c, fma_constant_c, fma_constant, to_float, to_float_constant,
                                    to_float_uniform}) {
        const auto lowered = LowerOne(word);
        INFO(std::hex << word.words[0] << ": " << lowered.error);
        REQUIRE(lowered);
    }
    REQUIRE(LowerOne(Flip(fma_uniform, 91)).error == CanonicalReason(91, "FFMA (uniform)"));
    REQUIRE(LowerOne(Flip(fma_uniform_c, 91)).error == CanonicalReason(91, "FFMA (uniform)"));
    for (const u32 bit : {32U, 37U}) {
        REQUIRE(LowerOne(Flip(fma_constant_c, bit)).error == ModelReason(bit, "FFMA"));
        REQUIRE(LowerOne(Flip(fma_constant, bit)).error == ModelReason(bit, "FFMA"));
        REQUIRE(LowerOne(Flip(to_float_constant, bit)).error == ModelReason(bit, "I2FP"));
    }
    for (const u32 bit : {62U, 63U}) {
        REQUIRE(LowerOne(Flip(to_float, bit)).error == ModelReason(bit, "I2FP"));
        REQUIRE(LowerOne(Flip(to_float_constant, bit)).error == ModelReason(bit, "I2FP"));
        REQUIRE(LowerOne(Flip(to_float_uniform, bit)).error == ModelReason(bit, "I2FP (uniform)"));
    }
    REQUIRE(LowerOne(Flip(to_float_uniform, 91)).error == CanonicalReason(91, "I2FP (uniform)"));
    // Warn (policy native_form_bits=warn): lowered as the real word, with one note.
    const auto warned = LowerOneIn(Flip(fma_uniform, 91), FormBitsMode::Warn);
    REQUIRE(warned);
    REQUIRE(SameExceptReport(warned, LowerOne(fma_uniform)));
    REQUIRE(warned.form_bit_anomalies == 1);
}

TEST_CASE("Native lowering refuses IMNMX and uniform SEL bits their declared forms do not model", "[native-lowering]") {
    // lowering/integer.h (S16.9 M12). Real words: IMNMX uniform 114be37000 stage4 @2b50, IMNMX constant 114cca7a00
    // stage4 @4500; SEL uniform, the Ocarina word of native_shader.cpp "Native SEL with a uniform second source"
    // (it needs UR4 in the reserve, so a native write to R220 comes first).
    const Instruction minmax_uniform{{0x1d1d7c17, 0x00000004, 0x0b800200, 0}};
    const Instruction minmax_constant{{0x1f1f7a17, 0x0181c400, 0x03800200, 0}};
    REQUIRE(LowerOne(minmax_uniform));
    REQUIRE(LowerOne(minmax_constant));
    REQUIRE(LowerOne(Flip(minmax_uniform, 91)).error == CanonicalReason(91, "IMNMX (uniform)"));
    for (const u32 bit : {32U, 37U}) REQUIRE(LowerOne(Flip(minmax_constant, bit)).error == ModelReason(bit, "IMNMX"));
    const Instruction write_r220{{0x01dc7810, 0x00000020, 0x07ffe0ff, 0x000fe200}};
    const Instruction select_uniform{{0x04177c07, 0x00000004, 0x08000000, 0x000fe400}};
    const auto lower_select = [&](const Instruction& select) {
        const std::array code{write_r220, select, Exit};
        return Shader::Ampere::LowerToMaxwell(code, {}, true, false);
    };
    const auto selected = lower_select(select_uniform);
    INFO("SEL error: " << selected.error);
    REQUIRE(selected);
    REQUIRE(lower_select(Flip(select_uniform, 91)).error == CanonicalReason(91, "SEL (uniform)"));
    for (const u32 bit : {62U, 63U, 72U, 73U})
        REQUIRE(lower_select(Flip(select_uniform, bit)).error == ModelReason(bit, "SEL (uniform)"));
    // The form does not read them: in the Warn mode each lowers to the real word's result.
    for (const u32 bit : {62U, 72U, 91U}) {
        const std::array code{write_r220, Flip(select_uniform, bit), Exit};
        const auto warned = Shader::Ampere::LowerToMaxwell(code, {}, true, false, 0, false, FormBitsMode::Warn);
        REQUIRE(SameExceptReport(warned, selected));
        REQUIRE(warned.form_bit_anomalies == 1);
    }
}

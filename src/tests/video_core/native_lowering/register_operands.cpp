// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The declared register operands of the native lowering (lowering/operands.h; native-shader-gaps.md S16.20.2 guard 1,
// S16.28): the checked accessor of the forms (Context::Reg) refuses a field its opcode does not declare and a declared
// register still inside the reserve, and returns the others. Builds with g++ -I src ... -lCatch2Main -lCatch2.
#include <string_view>
#include <catch2/catch_test_macros.hpp>
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"

namespace {
using Shader::Ampere::BarrierMode;
using Shader::Ampere::Instruction;
namespace Lowering = Shader::Ampere::Lowering;

constexpr Instruction Exit{{0x0000794d, 0x00000000, 0x03800000, 0x000fea00}};

/// MOV Rd, Rb (0x202): Rd at 16, Rb at 32; the program has no uniform register, so its reserve starts at R248 with
/// register spills (ScratchA & ~3).
constexpr Instruction MoveRegister(u32 destination, u32 source) {
    return {{0x00007202U | (destination << 16), source, 0x00000f00U, 0x000fe200U}};
}

struct Fixture {
    explicit Fixture(Instruction instruction) : code{instruction, Exit} {
        Lowering::ScanRegisterReserve(program);
        context.registers = &Lowering::RegistersOf(instruction.Bits(0, 12));
    }
    std::array<Instruction, 2> code;
    Lowering::Program program{code, {}, true, false, 0, Shader::Ampere::UniformBankBase, BarrierMode::Tokens};
    Lowering::Context context{program, 0, code[0]};
};
} // namespace

TEST_CASE("Native register accessor returns declared registers outside the reserve", "[native-register-operands]") {
    Fixture fixture{MoveRegister(3, 5)};
    REQUIRE(fixture.program.reserved_register == 248);
    CHECK(fixture.context.Reg(32) == 5);
    CHECK(fixture.context.Reg(16) == 3);
    CHECK(fixture.context.operand_error.empty());
    Fixture zero{MoveRegister(3, 255)};
    CHECK(zero.context.Reg(32) == 255);
    CHECK(zero.context.operand_error.empty());
}

TEST_CASE("Native register accessor refuses a field the opcode does not declare", "[native-register-operands]") {
    Fixture fixture{MoveRegister(3, 5)};
    CHECK(fixture.context.Reg(24) == 255);
    CHECK(fixture.context.operand_error == "native register field at 24 not declared for opcode 0x202");
    // The first refusal is the one kept.
    CHECK(fixture.context.Reg(64) == 255);
    CHECK(fixture.context.operand_error == "native register field at 24 not declared for opcode 0x202");
}

TEST_CASE("Native register accessor refuses a declared register left inside the reserve", "[native-register-operands]") {
    Fixture fixture{MoveRegister(3, 249)};
    CHECK(fixture.context.Reg(32) == 255);
    CHECK(fixture.context.operand_error == "native register field at 32 inside the lowering's reserve for opcode 0x202");
    Fixture below{MoveRegister(3, 247)};
    CHECK(below.context.Reg(32) == 247);
    CHECK(below.context.operand_error.empty());
}

TEST_CASE("Native register accessor reads the mapped uniform registers of a remapped opcode",
          "[native-register-operands]") {
    // ULEA (0x291) is remapped to LEA before its form runs: its fields then name the reserved mirrors of UR0..UR15.
    Fixture fixture{{{0x00007291U | (1U << 16) | (2U << 24), 3, 0x0800003fU, 0x000fe200U}}};
    fixture.context.insn.words[0] = (fixture.context.insn.words[0] & 0xffff) | (217U << 16) | (218U << 24);
    fixture.context.insn.words[1] = 219;
    CHECK(fixture.context.Reg(24) == 218);
    CHECK(fixture.context.Reg(32) == 219);
    CHECK(fixture.context.operand_error.empty());
}

TEST_CASE("Native shuffle lane register inside the reserve is refused, not read", "[native-register-operands]") {
    // SHFL.IDX R30, R24, R27 (0x589, from the unit tests' programs; not a register-form opcode): the lane register at
    // 32 used to reach the Maxwell SHFL as it was, the lowering's own scratch when it named R248 or above (the
    // leak verifier of S16.28 found it by substitution). The reserve of this program is R248 with spills, R250
    // without.
    constexpr auto shuffle = [](u32 lane) {
        return Instruction{{0x181e7589U, 0x00001e00U | lane, 0x00000000U, 0x000fe200U}};
    };
    const std::array low{shuffle(247), Exit};
    const auto accepted = Shader::Ampere::LowerToMaxwell(low, {}, true);
    REQUIRE(accepted);
    CHECK(((accepted.instructions.front() >> 20) & 0xff) == 247);
    const std::array reserved{shuffle(250), Exit};
    const auto shadowed = Shader::Ampere::LowerToMaxwell(reserved, {}, true);
    CHECK_FALSE(shadowed);
    CHECK(shadowed.error == "native register shadowing mode");
    const auto unspilled = Shader::Ampere::LowerToMaxwell(reserved, {}, false);
    CHECK_FALSE(unspilled);
    CHECK(unspilled.error == "native program uses lowering scratch registers");
}

TEST_CASE("Native uniform-handle sample with Rb in the reserve is refused by the shadow decision",
          "[native-register-operands]") {
    // TEX through a uniform handle (0xf60, the word of native_shader.cpp's uniform bank sample case): not a register-form
    // opcode, so its Rb at 32 reaches the shadow decision through the declared operands; the form's own guard
    // (b >= reserve) refused it before with its own reason, now the shadow decision does.
    constexpr auto sample = [](u32 b) {
        return Instruction{{0x1e097f60U, 0x30000400U | b, 0x081e01ffU, 0x000f4200U}};
    };
    const std::array low{sample(9), Exit};
    REQUIRE(Shader::Ampere::LowerToMaxwell(low, {}, true));
    const std::array reserved{sample(248), Exit};
    const auto refused = Shader::Ampere::LowerToMaxwell(reserved, {}, true);
    CHECK_FALSE(refused);
    CHECK(refused.error == "native register shadowing mode");
}

TEST_CASE("Native surface store data inside the reserve is refused, not stored", "[native-register-operands]") {
    // SUST.P.2D with four channels (0xb9b, from the unit tests' programs): its data registers at 32 used to reach the
    // Maxwell SUST as they were (the leak verifier of S16.28 found it by substitution; 0xb9b is not a register-form
    // opcode, and no list named it). The reserve of this program is R248 with spills, R250 without.
    constexpr auto store = [](u32 data) {
        return Instruction{{0x00007b9bU, 0x60000a00U | data, 0x00100f00U, 0x000fe200U}};
    };
    const std::array low{store(4), Exit};
    REQUIRE(Shader::Ampere::LowerToMaxwell(low, {}, true));
    const std::array reserved{store(250), Exit};
    const auto shadowed = Shader::Ampere::LowerToMaxwell(reserved, {}, true);
    CHECK_FALSE(shadowed);
    CHECK(shadowed.error == "native register shadowing mode");
    const auto unspilled = Shader::Ampere::LowerToMaxwell(reserved, {}, false);
    CHECK_FALSE(unspilled);
    CHECK(unspilled.error == "native program uses lowering scratch registers");
}

TEST_CASE("Every form of the native lowering declares its register operands", "[native-register-operands]") {
    // lowering/dispatch.h refuses to build a table with an undeclared form; this states the same at run time, with the
    // remapped uniform opcodes, whose declarations dispatch.h adds itself.
    u32 forms{};
    for (u32 opcode = 0; opcode < Lowering::OpcodeCount; ++opcode) {
        if (!Lowering::Handlers[opcode] && !Lowering::IsRemappedOpcode(opcode)) continue;
        ++forms;
        INFO("opcode " << opcode);
        CHECK(Lowering::RegistersOf(opcode).declared);
    }
    CHECK(forms == 232);
}

TEST_CASE("Native multi-register operand that runs into the reserve is refused", "[native-register-operands]") {
    // M18 (docs/native-shader-gaps.md S16.9, S16.22): TXD's gradients are four registers from Rb (the array TXD of
    // native_shader.cpp). The shadow decision used to look at the first one only, so gradients that start just below
    // the reserve were lowered as they were and read the first registers of the reserve. The form's own guard checks
    // fixed numbers (R247 and up), which a program using the uniform bank (reserve lower, here by the ULDC of the gather
    // case) never reaches. Now the whole span is inspected; the operand straddles a quartet into the reserve, which the
    // shadowing cannot borrow, so it is refused.
    constexpr Instruction uniform{{0x003e7ab9, 0, 0x800, 0}};
    constexpr auto gradients = [](u32 rb) {
        return Instruction{{0x04047b6cU, 0xa0800800U | rb, 0x001e0f06U, 0x000fe200U}};
    };
    std::array program{uniform, gradients(12), Exit};
    Lowering::Program scan{program, {}, true, false, 0, Shader::Ampere::UniformBankBase, BarrierMode::Tokens};
    Lowering::ScanRegisterReserve(scan);
    const u32 reserve = scan.reserved_register;
    REQUIRE(reserve < 240);
    REQUIRE(reserve % 4 == 0);
    program[1] = gradients(reserve - 4);
    REQUIRE(Shader::Ampere::LowerToMaxwell(program, {}, true));
    program[1] = gradients(reserve - 2);
    const auto refused = Shader::Ampere::LowerToMaxwell(program, {}, true);
    CHECK_FALSE(refused);
    CHECK(refused.error == "native register shadowing mode");
}

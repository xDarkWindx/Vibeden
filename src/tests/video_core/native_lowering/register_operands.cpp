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

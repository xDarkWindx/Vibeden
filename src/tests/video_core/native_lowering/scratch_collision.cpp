// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The test-only scratch collision checker of the native lowering (native_lowering/scratch_collision.h;
// native-shader-gaps.md S16.2, S16-D2): it finds a scratch written over a live native operand, a scratch outside the
// reserve written over a native register and a saved guard predicate overwritten, and finds nothing in real forms
// whose operands sit just below the reserve.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include "tests/video_core/native_lowering/scratch_collision.h"

namespace {
using Shader::Ampere::Instruction;
using Shader::Ampere::LoweredProgram;
namespace Check = Shader::Ampere::LoweringCheck;
namespace Op = Shader::Ampere::MaxwellOp;

constexpr Instruction Exit{{0x0000794d, 0x00000000, 0x03800000, 0x000fea00}};

// IADD3 R0, R246, R1, RZ (register form): native operands R246 (bits 24) and R1 (bits 32).
constexpr Instruction AddFromR246{{0xf6007210, 0x00000001, 0x000000ff, 0x00000000}};

LoweredProgram Sequence(std::initializer_list<u64> words) {
    LoweredProgram lowered;
    lowered.instructions = words;
    lowered.source_instruction_offsets = {0, static_cast<u32>(lowered.instructions.size())};
    return lowered;
}

bool Has(const Check::CheckResult& check, Check::CollisionKind kind, u32 reg) {
    return std::ranges::any_of(check.collisions, [&](const Check::Collision& c) { return c.kind == kind && c.reg == reg; });
}
} // namespace

TEST_CASE("Native lowering scratch checker finds a scratch written over a live operand", "[native-shader][native-lowering]") {
    const std::array code{AddFromR246, Exit};
    // MOV32I R246, 5 then IADD R0, R246, R1: the native R246 is read after the scratch write (ExtendedScratch6).
    const auto lowered = Sequence({Op::Mov32ImmediatePtFullMask | Shader::Ampere::ExtendedScratch6 | (u64{5} << 20),
                                   Op::IAddRegisterPt | (u64{Shader::Ampere::ExtendedScratch6} << 8) | (u64{1} << 20),
                                   Op::Exit});
    const auto outside = Check::CheckLowered(code, lowered, Shader::Ampere::ScratchA); // reserve from R250
    REQUIRE(Has(outside, Check::CollisionKind::OperandClobbered, Shader::Ampere::ExtendedScratch6));
    REQUIRE(Has(outside, Check::CollisionKind::UnreservedScratchWritten, Shader::Ampere::ExtendedScratch6));
    REQUIRE(outside.collisions.front().native_index == 0);
    REQUIRE(outside.unknown_words == 0);
    // The seed check of the funnel tests (ClobbersOperand) sees the same read after write, and none on R1.
    REQUIRE(Check::ReadsOperandAfterWrite(lowered.instructions, std::array{Shader::Ampere::ExtendedScratch6}));
    REQUIRE_FALSE(Check::ReadsOperandAfterWrite(lowered.instructions, std::array{1U}));
    // With R246 inside the reserve the native operand would have been shadowed or refused: no collision.
    REQUIRE(Check::CheckLowered(code, lowered, Shader::Ampere::ExtendedScratch0).collisions.empty());
}

TEST_CASE("Native lowering scratch checker finds an overwritten saved guard predicate", "[native-shader][native-lowering]") {
    const std::array code{AddFromR246, Exit};
    // P2R R253 (SavedGuardPredicate = ScratchD), a write of R253, R2P from R253.
    const auto lowered = Sequence({Op::P2RImmediatePt | Shader::Ampere::SavedGuardPredicate | (u64{255} << 8) | (u64{0x40} << 20),
                                   Op::Mov32ImmediatePtFullMask | Shader::Ampere::ScratchD,
                                   Op::R2PImmediatePt | (u64{Shader::Ampere::SavedGuardPredicate} << 8) | (u64{0x40} << 20),
                                   Op::Exit});
    const auto check = Check::CheckLowered(code, lowered, Shader::Ampere::ExtendedScratch0);
    REQUIRE(Has(check, Check::CollisionKind::SavedPredicateOverwritten, Shader::Ampere::ScratchD));
    REQUIRE(check.collisions.size() == 1);
}

TEST_CASE("Native lowering scratch checker finds nothing in forms with operands below the reserve", "[native-shader][native-lowering]") {
    // SHF.R.U64 R43, R246, R245, R247 (the funnel of S15.58 item 2, with its operands just below the reserve, R250 or
    // R248 with spills, where ExtendedScratch5..7 are not reserved): right_shift_u64_low writes only ScratchA and ScratchB.
    const std::array funnel{Instruction{{0xf62b7219, 0x000000f5, 0x000012f7, 0x000fe200}}, Exit};
    // USHF.R.U64 UR8, UR6, 24, UR7 (uniform bank in use) and the same form guarded by UP0 (a guarded uniform form,
    // SavedGuardPredicate saved and restored around it).
    const std::array uniform{Instruction{{0x06087899, 0x00000018, 0x08001207, 0x004fe400}}, Exit};
    const std::array guarded{Instruction{{0x06080899, 0x00000018, 0x08001207, 0x004fe400}}, Exit};
    for (const bool spills : {false, true}) {
        for (const auto code : {std::span<const Instruction>{funnel}, std::span<const Instruction>{uniform},
                                std::span<const Instruction>{guarded}}) {
            LoweredProgram lowered;
            const auto check = Check::LowerAndCheck(code, {}, spills, false, 0, true, &lowered);
            INFO("spills=" << spills << " word=" << code[0].words[0] << " error=" << lowered.error);
            REQUIRE(lowered);
            REQUIRE(check.unknown_words == 0);
            REQUIRE(check.collisions.empty());
        }
    }
}

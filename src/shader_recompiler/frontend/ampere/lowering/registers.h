// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The Maxwell registers the native lowering (frontend/ampere/lower_to_maxwell.h) reserves for itself, by name (Smell-D9
// step 2, docs/history/code-smells-2026-11-12.md 5; native-shader-gaps.md S16.2). A native operand at or above the
// reserve (register_limit in LowerToMaxwellPass) is shadowed or refused before lowering ("Scratch values and emulated
// uniform state occupy reserved high GPRs"). The bounds checks of single forms (a native operand compared with 246, 248,
// 249, 250 or 254) keep their numbers.
#pragma once

#include "common/common_types.h"

namespace Shader::Ampere {

/// R216 holds UR0; UR1..UR15 follow it (R217..R231) and UR16..UR62 sit below it (R168..R215), see uniform_register.
inline constexpr u32 UniformBankBase = 216;
/// The vector predicates P0..P6, saved while an instruction runs in the uniform predicate bank (uniform_predicate_bank).
inline constexpr u32 SavedVectorPredicates = 238;
/// The emulated uniform predicates UP0..UP6, as the bits of P6..P0 (R2P/P2R with mask 0x7f).
inline constexpr u32 UniformPredicates = 239;

/// R240..R249: scratch of the matrix, asynchronous copy and signed wide multiply sequences, inside the reserve only for a
/// program that has one of them (register_limit 240); some texture forms write R246..R249 too, guarded by their own
/// operand checks.
inline constexpr u32 ExtendedScratch0 = 240;
inline constexpr u32 ExtendedScratch1 = 241;
inline constexpr u32 ExtendedScratch2 = 242;
inline constexpr u32 ExtendedScratch3 = 243;
inline constexpr u32 ExtendedScratch4 = 244;
inline constexpr u32 ExtendedScratch5 = 245;
inline constexpr u32 ExtendedScratch6 = 246;
inline constexpr u32 ExtendedScratch7 = 247;
inline constexpr u32 ExtendedScratch8 = 248;
inline constexpr u32 ExtendedScratch9 = 249;

/// R250..R254: the scratch registers every program reserves, written inside one instruction's sequence.
inline constexpr u32 ScratchA = 250;
inline constexpr u32 ScratchB = 251;
inline constexpr u32 ScratchC = 252;
inline constexpr u32 ScratchD = 253;
inline constexpr u32 ScratchE = 254;
/// The vector P6 of a guarded uniform instruction, saved while P6 holds its uniform guard (save_predicate and
/// restore_predicate); the same register as ScratchD.
inline constexpr u32 SavedGuardPredicate = ScratchD;

} // namespace Shader::Ampere

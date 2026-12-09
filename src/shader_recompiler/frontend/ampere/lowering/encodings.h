// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The Maxwell encodings the native lowering (frontend/ampere/lower_to_maxwell.h) writes, by name (Smell-D9 step 1,
// docs/history/code-smells-2026-11-12.md 5; native-shader-gaps.md S16.2). Each value is the opcode bits of one
// maxwell.inc instruction, named after it (IADD (reg) is IAddRegister); the operands and modifiers stay at the use.
// A "Pt" name also has the guard predicate PT (bits 16-19 = 7): the word runs whatever the native guard is. The flow
// words carry the condition code test T (bits 0-4 = 0xf), as every flow word of the lowering does.
#pragma once

#include "common/common_types.h"

namespace Shader::Ampere::MaxwellOp {

/// The guard predicate field set to PT (bits 16-19 = 7).
inline constexpr u64 GuardPt = u64{7} << 16;
/// The condition code test T (always) of a flow instruction (bits 0-4 = 0xf).
inline constexpr u64 FlowTestT = 0xf;

// Integer, logic, shift, move, select and predicate.
inline constexpr u64 IAddRegister = 0x5c10000000000000ULL; ///< IADD (reg); bit 48 negates the second operand
inline constexpr u64 IAddRegisterPt = IAddRegister | GuardPt;
inline constexpr u64 IAdd32Immediate = 0x1c00000000000000ULL; ///< IADD32I
inline constexpr u64 IScaddRegister = 0x5c18000000000000ULL; ///< ISCADD (reg)
inline constexpr u64 IScaddRegisterPt = IScaddRegister | GuardPt;
inline constexpr u64 IMnmxRegister = 0x5c20000000000000ULL; ///< IMNMX (reg)
inline constexpr u64 IMnmxRegisterPt = IMnmxRegister | GuardPt;
inline constexpr u64 IMnmxImmediate = 0x3820000000000000ULL; ///< IMNMX (imm)
inline constexpr u64 IMnmxImmediatePt = IMnmxImmediate | GuardPt;
inline constexpr u64 XmadRegister = 0x5b00000000000000ULL; ///< XMAD (reg)
inline constexpr u64 XmadImmediate = 0x3600000000000000ULL; ///< XMAD (imm)
inline constexpr u64 PopcRegister = 0x5c08000000000000ULL; ///< POPC (reg)
inline constexpr u64 FloRegister = 0x5c30000000000000ULL; ///< FLO (reg)
inline constexpr u64 FloRegisterPt = FloRegister | GuardPt;
inline constexpr u64 BfeImmediate = 0x3800000000000000ULL; ///< BFE (imm)
inline constexpr u64 BfiImmediate = 0x36f0000000000000ULL; ///< BFI (imm)
inline constexpr u64 Sured = 0xeb40000000000000ULL; ///< SURED
inline constexpr u64 Suatom = 0xea00000000000000ULL; ///< SUATOM (bound descriptor): op at 29, type at 33
inline constexpr u64 LopRegister = 0x5c40000000000000ULL; ///< LOP (reg); bits 41-42 the operation (1: OR)
inline constexpr u64 LopRegisterPt = LopRegister | GuardPt;
inline constexpr u64 LopImmediate = 0x3840000000000000ULL; ///< LOP (imm)
inline constexpr u64 LopImmediatePt = LopImmediate | GuardPt;
inline constexpr u64 Lop32Immediate = 0x0400000000000000ULL; ///< LOP32I; bits 53-54 the operation
inline constexpr u64 Lop32ImmediatePt = Lop32Immediate | GuardPt;
inline constexpr u64 Lop3Register = 0x5be0000000000000ULL; ///< LOP3 (reg)
inline constexpr u64 ShrRegister = 0x5c28000000000000ULL; ///< SHR (reg); 0 for a shift of 32 or more
inline constexpr u64 ShrRegisterPt = ShrRegister | GuardPt;
inline constexpr u64 ShlRegister = 0x5c48000000000000ULL; ///< SHL (reg); 0 for a shift of 32 or more
inline constexpr u64 ShlRegisterPt = ShlRegister | GuardPt;
inline constexpr u64 ShrImmediate = 0x3828000000000000ULL; ///< SHR (imm); bit 48 signed
inline constexpr u64 ShrImmediatePt = ShrImmediate | GuardPt;
inline constexpr u64 ShlImmediate = 0x3848000000000000ULL; ///< SHL (imm)
inline constexpr u64 ShlImmediatePt = ShlImmediate | GuardPt;
inline constexpr u64 ShfRightRegister = 0x5cf8000000000000ULL; ///< SHF (r reg)
inline constexpr u64 ShfLeftRegister = 0x5bf8000000000000ULL; ///< SHF (l reg)
inline constexpr u64 ShfRightImmediate = 0x38f8000000000000ULL; ///< SHF (r imm)
inline constexpr u64 ShfLeftImmediate = 0x36f8000000000000ULL; ///< SHF (l imm)
inline constexpr u64 MovRegister = 0x5c98000000000000ULL; ///< MOV (reg)
inline constexpr u64 MovRegisterPt = MovRegister | GuardPt;
inline constexpr u64 MovCbuf = 0x4c98000000000000ULL; ///< MOV (cbuf)
inline constexpr u64 MovCbufPt = MovCbuf | GuardPt;
inline constexpr u64 Mov32Immediate = 0x0100000000000000ULL; ///< MOV32I; bits 12-15 the lane mask
inline constexpr u64 Mov32ImmediatePtFullMask = Mov32Immediate | GuardPt | (u64{15} << 12); ///< all four lanes
inline constexpr u64 SelRegister = 0x5ca0000000000000ULL; ///< SEL (reg)
inline constexpr u64 SelRegisterPt = SelRegister | GuardPt;
inline constexpr u64 ISetpRegister = 0x5b60000000000000ULL; ///< ISETP (reg)
inline constexpr u64 ISetpRegisterPt = ISetpRegister | GuardPt;
inline constexpr u64 ISetRegister = 0x5b50000000000000ULL; ///< ISET (reg)
inline constexpr u64 PSetp = 0x5090000000000000ULL; ///< PSETP
inline constexpr u64 PSetpPt = PSetp | GuardPt;
inline constexpr u64 P2RImmediate = 0x38e8000000000000ULL; ///< P2R (imm)
inline constexpr u64 P2RImmediatePt = P2RImmediate | GuardPt;
inline constexpr u64 R2PImmediate = 0x38f0000000000000ULL; ///< R2P (imm)
inline constexpr u64 IcmpRegisterPt = 0x5b40000000000000ULL | GuardPt; ///< ICMP (reg): Rd = (Rc op 0) ? Ra : Rb, op at 49
inline constexpr u64 SelImmediate = 0x38a0000000000000ULL; ///< SEL (imm); Rd = P ? Ra : imm, P at 39-42
inline constexpr u64 R2PImmediatePt = R2PImmediate | GuardPt;
inline constexpr u64 I2IRegister = 0x5ce0000000000000ULL; ///< I2I (reg)
inline constexpr u64 Shfl = 0xef10000000000000ULL; ///< SHFL
inline constexpr u64 ShflPt = Shfl | GuardPt;
inline constexpr u64 Vote = 0x50d8000000000000ULL; ///< VOTE
inline constexpr u64 VotePt = Vote | GuardPt;
inline constexpr u64 S2R = 0xf0c8000000000000ULL; ///< S2R

// Float, half and conversion.
inline constexpr u64 FAddRegister = 0x5c58000000000000ULL; ///< FADD (reg)
inline constexpr u64 FMulRegister = 0x5c68000000000000ULL; ///< FMUL (reg)
inline constexpr u64 FMul32Immediate = 0x1e00000000000000ULL; ///< FMUL32I
inline constexpr u64 FFmaRegister = 0x5980000000000000ULL; ///< FFMA (reg)
inline constexpr u64 FMnmxRegister = 0x5c60000000000000ULL; ///< FMNMX (reg)
inline constexpr u64 FSetRegister = 0x5800000000000000ULL; ///< FSET (reg)
inline constexpr u64 FSetpRegister = 0x5bb0000000000000ULL; ///< FSETP (reg)
inline constexpr u64 FSwzAdd = 0x50f8000000000000ULL; ///< FSWZADD
inline constexpr u64 Mufu = 0x5080000000000000ULL; ///< MUFU
inline constexpr u64 HFma2Register = 0x5d00000000000000ULL; ///< HFMA2 (reg)
inline constexpr u64 HMul2Register = 0x5d08000000000000ULL; ///< HMUL2 (reg)
inline constexpr u64 HAdd2Register = 0x5d10000000000000ULL; ///< HADD2 (reg)
inline constexpr u64 HSet2Register = 0x5d18000000000000ULL; ///< HSET2 (reg)
inline constexpr u64 HSetp2Register = 0x5d20000000000000ULL; ///< HSETP2 (reg)
inline constexpr u64 TensorMulAdd = 0x5d30000000000000ULL; ///< TENSOR_MUL_ADD (the HMMA pseudo instruction of maxwell.inc)
inline constexpr u64 F2FRegister = 0x5ca8000000000000ULL; ///< F2F (reg)
inline constexpr u64 F2FCbuf = 0x4ca8000000000000ULL; ///< F2F (cbuf)
inline constexpr u64 F2IRegister = 0x5cb0000000000000ULL; ///< F2I (reg)
inline constexpr u64 I2FRegister = 0x5cb8000000000000ULL; ///< I2F (reg)

// Memory, attributes, texture and surface.
inline constexpr u64 Ldc = 0xef90000000000000ULL; ///< LDC
inline constexpr u64 Ldg = 0xeed0000000000000ULL; ///< LDG
inline constexpr u64 Stg = 0xeed8000000000000ULL; ///< STG
inline constexpr u64 Lds = 0xef48000000000000ULL; ///< LDS
inline constexpr u64 Sts = 0xef58000000000000ULL; ///< STS
inline constexpr u64 Ldl = 0xef40000000000000ULL; ///< LDL
inline constexpr u64 Stl = 0xef50000000000000ULL; ///< STL
inline constexpr u64 Atom = 0xed00000000000000ULL; ///< ATOM
inline constexpr u64 AtomCas = 0xeef0000000000000ULL; ///< ATOM (cas)
inline constexpr u64 Atoms = 0xec00000000000000ULL; ///< ATOMS
inline constexpr u64 Red = 0xebf8000000000000ULL; ///< RED
inline constexpr u64 Suld = 0xeb00000000000000ULL; ///< SULD
inline constexpr u64 Sust = 0xeb20000000000000ULL; ///< SUST
inline constexpr u64 SustD = 0xeb38000000000000ULL; ///< SUST.D (byte-addressed direct surface store)
inline constexpr u64 Ald = 0xefd8000000000000ULL; ///< ALD
inline constexpr u64 Ast = 0xeff0000000000000ULL; ///< AST
inline constexpr u64 Ipa = 0xe000000000000000ULL; ///< IPA
inline constexpr u64 Pixld = 0xefe8000000000000ULL; ///< PIXLD
inline constexpr u64 IsbeNx2 = 0xefc0000000000000ULL; ///< ISBE (nx2), the Switch 2 pseudo instruction of task and mesh programs
inline constexpr u64 OutRegister = 0xfbe0000000000000ULL; ///< OUT (reg)
inline constexpr u64 OutImmediate = 0xf6e0000000000000ULL; ///< OUT (imm)
inline constexpr u64 Tex = 0xc000000000000000ULL; ///< TEX
inline constexpr u64 TexBindless = 0xde80000000000000ULL; ///< TEX (b)
inline constexpr u64 TexsF32 = 0xd800000000000000ULL; ///< TEXS, bit 59 (precision) F32
inline constexpr u64 TexsF16 = 0xd000000000000000ULL; ///< TEXS, bit 59 (precision) F16
inline constexpr u64 TldsF32 = 0xda00000000000000ULL; ///< TLDS, bit 59 (precision) F32
inline constexpr u64 Tld = 0xdc00000000000000ULL; ///< TLD; bit 55 the level (LL) in the meta register
inline constexpr u64 TldBindless = 0xdd00000000000000ULL; ///< TLD (b)
inline constexpr u64 Tld4 = 0xc800000000000000ULL; ///< TLD4
inline constexpr u64 Tld4Bindless = 0xdec0000000000000ULL; ///< TLD4 (b)
inline constexpr u64 Tld4S = 0xdf00000000000000ULL; ///< TLD4S
inline constexpr u64 Txd = 0xde00000000000000ULL; ///< TXD
inline constexpr u64 TxdBindless = 0xde40000000000000ULL; ///< TXD (b)
inline constexpr u64 Txq = 0xdf48000000000000ULL; ///< TXQ
inline constexpr u64 TxqBindless = 0xdf50000000000000ULL; ///< TXQ (b)
inline constexpr u64 Tmml = 0xdf58000000000000ULL; ///< TMML
inline constexpr u64 TmmlBindless = 0xdf60000000000000ULL; ///< TMML (b)

// Control flow, barriers and the rest.
inline constexpr u64 Bra = 0xe240000000000000ULL | FlowTestT; ///< BRA; test T
inline constexpr u64 Brx = 0xe250000000000000ULL | FlowTestT; ///< BRX; test T
inline constexpr u64 Cal = 0xe260000000000000ULL | GuardPt | FlowTestT; ///< CAL; guard PT, test T
inline constexpr u64 Ret = 0xe320000000000000ULL | GuardPt | FlowTestT; ///< RET; guard PT, test T
inline constexpr u64 Exit = 0xe300000000000000ULL | FlowTestT; ///< EXIT; test T
inline constexpr u64 Kil = 0xe330000000000000ULL | FlowTestT; ///< KIL; test T
inline constexpr u64 Ssy = 0xe290000000000000ULL | GuardPt | FlowTestT; ///< SSY; guard PT, test T
inline constexpr u64 Pbk = 0xe2a0000000000000ULL | GuardPt | FlowTestT; ///< PBK; guard PT, test T
inline constexpr u64 Brk = 0xe340000000000000ULL | GuardPt | FlowTestT; ///< BRK; guard PT, test T
inline constexpr u64 Sync = 0xf0f8000000000000ULL | GuardPt | FlowTestT; ///< SYNC; guard PT, test T
inline constexpr u64 Bar = 0xf0a8000000000000ULL; ///< BAR
inline constexpr u64 Membar = 0xef98000000000000ULL; ///< MEMBAR
inline constexpr u64 Nop = 0x50b0000000000000ULL | (FlowTestT << 8); ///< NOP; test T in bits 8-12

} // namespace Shader::Ampere::MaxwellOp

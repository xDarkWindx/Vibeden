// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/common_types.h"

// The two revisions of the shader translation the two shader caches share (docs/architecture-plan.md 12.6, R1;
// docs/speed-round.md V7.2).
//
// A cached record holds the program code after the native lowering, the answers the translation's reads got from the
// environment, and the pipeline key. It holds no IR and no SPIR-V: loading a cache translates, emits and builds every
// pipeline again with the code of the build that reads it. So the two revisions answer different questions:
//   - RECORD_REVISION is what a record means. Bump it when the native lowering's output changes (the cached code and
//     the program hash computed on it stop being this build's: docs/native-shader-gaps.md S15.73), when the record
//     format changes, or when a live environment starts answering a recorded read differently (the old answer stays
//     in the record). It is the only one in each backend's CACHE_VERSION (its own base plus RECORD_REVISION), so a
//     bump drops both caches.
//   - TRANSLATION_REVISION is what is computed from a record: frontend, IR passes, backends, the host or profile fields
//     both backends fill alike. Bump it on every change of the translation's output, as before; it no longer drops the
//     caches, because the load already translates each record with this build's code.
//   A lowering change usually changes the translation's output too: then both go up. When in doubt about which one a
//   change needs, bump RECORD_REVISION: a wrong TRANSLATION_REVISION bump makes a run use records of an older lowering,
//   which is the defect of S15.73.
//   A change that only one backend's translation sees and that changes what its records mean bumps that backend's
//   base in its pipeline cache (as the compute storage buffer limit of inventory 7.9.50).
// tools/native-shader-harness/fingerprint.sh check fails when the lowered code of a program of the dump archive changed
// while RECORD_REVISION did not, and when its translation changed while TRANSLATION_REVISION did not
// (docs/dumps/translation.fingerprint).
//
// History (the Vulkan and OpenGL versions each bump gave). Up to 8 there was one revision, TRANSLATION_REVISION, and
// every bump dropped both caches; the split (V7.2) reached dev after revision 8 and started both revisions at 8, so the
// cache versions stayed Vulkan 47 and OpenGL 25. From there on the two count separately, and an entry says which one went
// up.
//   (Vulkan 38: task and mesh environments carry their mesh state, B4, docs/native-shader-gaps.md S15.37 contract 2;
//    OpenGL 17. Before this revision existed: the bases below start after it.)
//   1 (Vulkan 39, OpenGL 18): the cached programs are the code after the native lowering, so a lowering fix does not
//     reach a cached program: the lowering of 2026-11-13 (native-shader-gaps.md S15.73) drops the caches written
//     before it.
//   2 (40, 19): the ISBEWR data register and the other store data operands are shadowed (native-shader-gaps.md S16.21).
//   3 (41, 20): storage buffers behind a pointer table (gpu-contract-inventory.md 7.9.42): more descriptors in the
//     programs that read one, so the pipelines of the caches written before it go.
//   4 (42, 21): the native lowering refuses a SHFL lane register, a SUST data register or a multi-register operand
//     that reaches its reserve instead of reading its own state there (native-shader-gaps.md S16.28). No known program
//     does; the bump follows the rule that every change of the lowering's output drops the cached programs.
//   5 (43, 22): constant propagation folds products by 0 and 1 and the recombined halves of an XMAD by 1
//     (native-shader-gaps.md M16): the translation of any program with such multiplies changes, and a storage binding
//     can move to its pointer.
//   6 (44, 23): pointer arrays and tables behind a phi, a select or an array slot in native compute programs
//     (gpu-contract-inventory.md 7.9.46, M17 phase 2): more descriptors, and those accesses stay global.
//   7 (45, 24): a base that is a phi or select of immediates creates no pointer array of its own (7.9.48).
//   Vulkan base 38 -> 39 (Vulkan 46, OpenGL unchanged at 24): native compute programs are translated with 128 storage
//     buffers, the limit the Vulkan buffer cache now binds (7.9.50, M17 phase 2 stage B): the programs that went past
//     32 keep more descriptors. OpenGL still passes 32.
//   8 (47, 25): storage buffer candidates are told apart by the constant buffer index too
//     (gpu-contract-inventory.md 7.9.54, 7.9-B9): two buffers with a pointer at the same offset are two candidates, so
//     a stored program can bind and route differently.
//   Translation 9 (records unchanged): a texture handle read as c[b][x << s] is an array with stride 1 << s, and the
//     handle search does not look into a constant buffer read's address (docs/native-shader-gaps.md S18 D1, S18-B2):
//     5 FE fragments that took their index's word as the handle now bind the array.
//   Record 9 (Vulkan 48, OpenGL 26): REDUX under a vector predicate guard lowers (docs/native-shader-gaps.md S19.1): a
//     PRAGMATA program of the dump archive that was refused lowers now.
//   Translation 10 (records unchanged): every SPIR-V compare-exchange loop (emulated atomics, sub-word stores) carries
//     the value the exchange returned instead of loading the word again each turn (a stale load never matched on AMD:
//     a GPU hang in an Ocarina compute program, docs/findings.md); the f16x2 loops store a U32 word.
//   Translation 11 (records unchanged): dynamic texture arrays combined with a separate fixed secondary sampler word
//     are tracked and bound with an unindexed secondary word; conditional Phis are resolved before buffer-handle checks.
//   Record 11 / Translation 13 (Vulkan 50, OpenGL 28): Ampere lowering adds general 0xb60 TEX (ARRAY_2D LB+DC,
//     ARRAY_CUBE, mixed banks, FP16), 0x361 2D.LL/LB/LZ, 0xb66 TLD 2D/1D.LL, USHF wrap/predication/U64,
//     SHF.R.W.U32.HI, full-mask WARPSYNC, LEA neg-cbuf/uniform carry-out/LEA.HI.X, LDS uniform+scaled, LDGSTS
//     promoted copy, LDG.E.128.STRONG.SM, STG.E.128, F2I.F16.NTZ, HSETP2 A abs/neg, FSEL.UR (0xc08), Shadow::Borrow
//     on IMNMX.UR/ISETP.cbuf/LEA.UR/SEL/IMAD.cbuf, and Phi aligned dynamic cbuf texture array offsets.
//   Record 12 / Translation 14 (Vulkan 51, OpenGL 29): Ampere lowering adds FRND.F16 (0x307), F2FP.UR (0xc3e),
//     SUST.D.BA.2D (0xb9d), and ExtendedScratch6 TEX metadata; Maxwell/IR/SPIR-V add byte-addressed B32 compute
//     surface stores with coherent image barriers and packed R16 shadow backing.
//   Translation 15 (records unchanged): TexturePass skips memory loads, texture results, and float math when
//     tracking cbuf handles across reused-register Phi webs, with cycle protection for BitwiseOr32.
//   Translation 16 (records unchanged): SPIR-V UndefU1/UndefU32 emit false/0 instead of OpUndef by default.
//   Record 13 / Translation 17: Ampere HFMA2 H0_NH1 swaps halves and negates low half, HFMA2.RELU predicate
//     preserves un-clamped value on false, and SPIR-V Clamp/FPMin/FPMax use NaN-defined OpNMin/OpNMax.
//   Translation 18 (records unchanged): native LDG.CG propagates coherent global memory to SPIR-V SSBO Coherent
//     decoration, and OpControlBarrier carries UniformMemory/ImageMemory when global/image memory is written or coherent.
//   Record 15 / Translation 20: Ampere USEL scans back up to 8 non-uniform non-branching instructions to fold
//     UISETP + USEL into IMNMX.U32 for indirect jump-table tracking (ported from Djihads80/eglantine cefcf3a9);
//     ProgramCapture recognizes IMAD.SHL.U32 (0x824 * 4) beside SHF.L for BRX jump-table capture.
//   Record 16 / Translation 21: Ampere lowering adds cx[URn][offset] bindless constant-buffer operands decoded from
//     URn:UR(n+1) into read-only storage descriptors; BufferTexture supports constant And/UMax/Or handle transforms
//     and compute-stage buffer-backed texture arrays.
//   Record 16 / Translation 22: CollectPointerSlots peels constant IAdd32 offsets over Phi/Select of scaled
//     array indices; Vulkan compute dynamic pointer arrays bind via a runtime-coalesced SSBO pool with exact
//     [base, end) range metadata; SPIR-V native global bounds rejects null (0) base addresses.
//   Record 17 / Translation 23: Ampere lowering adds LDC cx[URn][Ra+imm] (0x582), bindless ULDC cx[URn][imm] (0xab9),
//     PIXLD.MY_INDEX (0x925), ISBERD.O mesh output reads (0x923), ATOMG integer ops (0x3a8/0x9a8), DEPBAR SB0..SB5
//     (0x91a), 0xf60 1D/AOFFI uniform-handle sampling, and 64-bit SURED/image atomics (ImageFormat::R64_UINT).
//   Record 18 / Translation 24: Ampere lowering adds MATCH.ANY (0x3a1), TXD.B (0x36d), ATOMG.E.CAS (0x3a9),
//     SHF cbuf high word (0x619), FMNMX register shadowing, and persistent-loop BRA self-loop termination;
//     SPIR-V adds packed mesh EmitIsbeWriteMapU32 and Set 1 global bindless texture heap routing.
//   Translation 25 (records unchanged): Maxwell CFG adds PRET/RET stack flow analysis; SPIR-V adds tessellation
//     level patch reads, per-vertex ClipDistance tessellation varyings, and passthrough TCS synthesis when TCS is absent.
namespace Shader {
inline constexpr u32 RECORD_REVISION = 18;
inline constexpr u32 TRANSLATION_REVISION = 25;
} // namespace Shader

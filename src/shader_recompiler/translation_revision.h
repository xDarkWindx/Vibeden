// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/common_types.h"

// The revision of the shader translation the two shader caches share (docs/architecture-plan.md 12.6, R1).
//
// The cached programs are the code after the native lowering, and the pipelines rebuilt from a cache are translated
// again by the code of the build that reads it: a change of the lowering's or the translator's output does not reach
// a cached program unless the cache is dropped (AGENTS.md 11, docs/native-shader-gaps.md S15.73). Each backend's
// CACHE_VERSION is its own base plus this revision:
//   - a change of the shared translation's output (lowering, frontend, IR passes, the host or profile fields both
//     backends fill alike) bumps TRANSLATION_REVISION here, which drops both caches;
//   - a change that only one backend's translation sees (a field only that backend's pipeline cache passes, such as
//     the compute storage buffer limit of inventory 7.9.50) bumps that backend's base in its pipeline cache.
// tools/native-shader-harness/fingerprint.sh check fails when the translation of the dump archive changed while this
// revision and the Vulkan cache version did not (docs/dumps/translation.fingerprint).
//
// History (the Vulkan and OpenGL versions each bump gave):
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
namespace Shader {
inline constexpr u32 TRANSLATION_REVISION = 8;
} // namespace Shader

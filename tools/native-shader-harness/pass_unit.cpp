// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The translation unit of GlobalMemoryToStorageBufferPass and its units for store_extent_mutants.py: the includes are
// resolved through the include path, where the directory of a mutant comes before src/, so a mutated copy of one of
// them is what compiles (the pass and its units in ir_opt/global_memory/, docs/architecture-plan.md 12.6.7, R7).
#include "shader_recompiler/ir_opt/global_memory/address_tracking.cpp"
#include "shader_recompiler/ir_opt/global_memory/pointer_tables.cpp"
#include "shader_recompiler/ir_opt/global_memory/store_extent_prover.cpp"
#include "shader_recompiler/ir_opt/global_memory_to_storage_buffer_pass.cpp"

# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutate copies; compile each; run every target alone; count only normal assertion failures as kills.

Signals, unexpected exceptions, empty selections and tool failures are executor errors (exit 2)."""
import concurrent.futures
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "common"))
from catch2_executor import ExecutorError, run_case as run_case_with, run_controls  # noqa: E402
from scenarios import clean_env  # noqa: E402

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
OUT = Path(os.environ.get("POLICY_MUTANTS_OUT", "/tmp/policy-mutants"))
MACHINE = "common/policy.h"
REGISTRY = "core/policy_registry.h"
LEAF = "core/held_write_policy.h"
CWO = "video_core/renderer_vulkan/compute_write_order.h"
NAF = "video_core/engines/native_acquire_fences.h"
PCO = "video_core/renderer_vulkan/pipeline_cache_owner.h"
HWA = "video_core/held_write_answer.h"
DSK = "video_core/diag_skip.h"
DCE = "video_core/diag_ceiling.h"
FBB = "video_core/feedback_barrier.h"
GTP = "video_core/gpu_thread_placement.h"
RTB = "video_core/buffer_cache/read_traps.h"
RTC = "core/read_trap_pages.h"
RDL = "video_core/buffer_cache/read_downloads.h"
FRW = "video_core/buffer_cache/fence_rewrites.h"
DLT = "video_core/buffer_cache/download_lots.h"
SIP = "video_core/submit_in_packet.h"
LWG = "core/landing_write_gate.h"
RDA = "video_core/rasterizer_download_area.h"
TC_SRC = "video_core/texture_cache/texture_cache.h"
VKR_SRC = "video_core/renderer_vulkan/vk_rasterizer.cpp"
GPU_SRC = "video_core/gpu.cpp"
MEM_SRC = "core/memory.cpp"

# Regexes must match exactly once (or explicitly twice); changes live only in the scratch include tree.
MUTATIONS = [
    ("alias-over-policy", MACHINE, r"candidate\[i\]\.mode = m;", "candidate[i].mode = candidate[i].alias_valid ? result.selected[i].mode : m;"),
    ("default-over-alias", MACHINE, r"selected\.mode = \*mode;", "selected.mode = entry.default_mode;"),
    ("ignore-policy", MACHINE, r'result\.policy_raw = read\("EDEN_POLICY"\);', 'result.policy_raw = std::nullopt;'),
    ("ignore-alias", MACHINE, r'selected\.alias_raw = read\(entry.alias\);', 'selected.alias_raw = read("__IGNORED_ALIAS__");'),
    ("accept-unknown-name", MACHINE, r'errors.push_back\("unknown policy.*?\);', '(void)known;'),
    ("accept-unknown-mode", MACHINE, r'errors.push_back\("unknown mode.*?\);', '(void)mode;'),
    ("accept-repeated-name", MACHINE, r'errors.push_back\("repeated policy.*?\);', '(void)seen;'),
    ("accept-empty-item", MACHINE, r'errors.emplace_back\(\s*"empty item.*?\);', '(void)item;'),
    ("accept-trailing-comma", MACHINE, r'start <= raw.size\(\)', 'start < raw.size()'),
    ("accept-missing-equal", MACHINE, r'errors.push_back\("item.*?lacks.*?\);', '(void)item;'),
    ("partial-transaction", MACHINE, r'if \(!errors.empty\(\)\) \{\n        result.problems', 'if (!errors.empty()) {\n        result.selected = candidate;\n        result.problems'),
    ("bad-alias-resets-others", MACHINE, r'if \(!mode \|\| !constraints.empty\(\)\) \{', 'if (!mode || !constraints.empty()) {\n            for (size_t j = 0; j < entries.size(); ++j) { result.selected[j].mode = entries[j].default_mode; }'),
    ("ignore-requires", MACHINE, r'const auto constraints = ConstraintErrors\(entries, candidate\);', 'const std::vector<std::string> constraints;', 2),
    ("eager-requires", MACHINE, r'candidate\[i\]\.origin = Origin::Policy;', 'candidate[i].origin = Origin::Policy;\n                    const auto early = ConstraintErrors(entries, candidate);\n                    errors.insert(errors.end(), early.begin(), early.end());'),
    ("metadata-accept-invalid-defaults", MACHINE, r'errors = ConstraintErrors\(entries, defaults\);', 'errors.clear();'),
    ("ignore-Settings-at-start", REGISTRY, r'settings.gpu_accuracy', 'std::string{"High"}'),
    ("ignore-boundary", MACHINE, r'e.boundary != Boundary::Process', 'false'),
    ("grain-default-64", REGISTRY, r'kGrainModes,\s*0,', 'kGrainModes,\n     1,'),
    # contained_images (docs/gpu-contract-inventory.md 7.10.18).
    ("contained-default-keep", REGISTRY, r'kContainedImagesModes, 0,', 'kContainedImagesModes, 1,'),
    ("contained-projection-reversed", REGISTRY, r'Sel\(resolution, "contained_images"\)\.mode == 0;', 'Sel(resolution, "contained_images").mode != 0;'),
    ("contained-projection-reads-native-time", REGISTRY, r'Sel\(resolution, "contained_images"\)\.mode == 0;', 'Sel(resolution, "native_gpu_time").mode == 0;'),
    ("contained-mitigation-note-missing", REGISTRY, r'"mitigation: bytes of a discarded image that the new target does not cover are not written back; a read of "\s*"them through the GPU caches or as a command logs an error"', '""'),
    ("contained-classified-compat", REGISTRY, r'\{"discard", "experimental",', '{"discard", "compat",'),
    # native_gpu_time (docs/ocarina-walk-design.md 9.1, P-1).
    ("native-time-default-legacy", REGISTRY, r'kNativeGpuTimeModes, 0,', 'kNativeGpuTimeModes, 1,'),
    ("native-time-projection-reversed", REGISTRY, r'Sel\(resolution, "native_gpu_time"\)\.mode == 0;', 'Sel(resolution, "native_gpu_time").mode != 0;'),
    ("native-time-projection-reads-contained", REGISTRY, r'Sel\(resolution, "native_gpu_time"\)\.mode == 0;', 'Sel(resolution, "contained_images").mode == 0;'),
    ("native-time-classified-compat", REGISTRY, r'\{"nanoseconds", "experimental",', '{"nanoseconds", "compat",'),
    # barrier_noop_fallback (docs/native-shader-gaps.md S15.22).
    ("barrier-noop-default-off", REGISTRY, r'kBarrierNoopFallbackModes, 0,', 'kBarrierNoopFallbackModes, 1,'),
    ("barrier-noop-projection-reversed", REGISTRY, r'Sel\(resolution, "barrier_noop_fallback"\)\.mode == 0;', 'Sel(resolution, "barrier_noop_fallback").mode != 0;'),
    ("barrier-noop-projection-reads-depth", REGISTRY, r'Sel\(resolution, "barrier_noop_fallback"\)\.mode == 0;', 'Sel(resolution, "native_gpu_time").mode == 0;'),
    ("barrier-noop-on-classified-compat", REGISTRY, r'\{"on", "experimental",\s*"mitigation: programs', '{"on", "compat",\n     "mitigation: programs'),
    ("barrier-noop-mitigation-note-missing", REGISTRY, r'"mitigation: programs the token model refuses at a barrier run with BSSY/BSYNC/BREAK as no-ops; lane "\s*"reconvergence there is not proven; move the shader disk cache away when changing the mode"', '""'),
    # texture_handle_float_arm (docs/native-shader-gaps.md S15.21).
    ("float-arm-default-refuse", REGISTRY, r'kTextureHandleFloatArmModes, 0,', 'kTextureHandleFloatArmModes, 1,'),
    ("float-arm-projection-reversed", REGISTRY, r'Sel\(resolution, "texture_handle_float_arm"\)\.mode == 0;', 'Sel(resolution, "texture_handle_float_arm").mode != 0;'),
    ("float-arm-projection-reads-barrier", REGISTRY, r'Sel\(resolution, "texture_handle_float_arm"\)\.mode == 0;', 'Sel(resolution, "barrier_noop_fallback").mode == 0;'),
    ("float-arm-accept-classified-compat", REGISTRY, r'\{"accept", "experimental",', '{"accept", "compat",'),
    ("float-arm-mitigation-note-missing", REGISTRY, r'"mitigation: if the unproven arm runs, the use samples the other arms\' handle instead of what the arm\'s bits would "\s*"name; move the shader disk cache away when changing the mode"', '""'),
    # native_table_pointers (docs/gpu-contract-inventory.md 7.9.42 and 7.9.46).
    ("table-pointers-default-off", REGISTRY, r'kNativeTablePointersModes, 0,', 'kNativeTablePointersModes, 1,'),
    ("table-pointers-projection-reversed", REGISTRY, r'Sel\(resolution, "native_table_pointers"\)\.mode == 0 \? NativeTablePointers::Bind', 'Sel(resolution, "native_table_pointers").mode == 0 ? NativeTablePointers::Off'),
    ("table-pointers-projection-reads-float-arm", REGISTRY, r'Sel\(resolution, "native_table_pointers"\)\.mode == 0 \?', 'Sel(resolution, "texture_handle_float_arm").mode == 0 ?'),
    ("table-pointers-direct-restored", REGISTRY, r'std::array<Machine::Mode, 2> kNativeTablePointersModes\{\{\n    \{"bind", "experimental",\n     "new default; A/B against off owed before main; move the shader disk cache away when changing the mode"\},\n', 'std::array<Machine::Mode, 3> kNativeTablePointersModes{{\n    {"bind", "experimental",\n     "new default; A/B against off owed before main; move the shader disk cache away when changing the mode"},\n    {"direct", "experimental", ""},\n'),
    ("table-pointers-bind-classified-compat", REGISTRY, r'\{"bind", "experimental",\s*"new default; A/B against off', '{"bind", "compat",\n     "new default; A/B against off'),
    ("table-pointers-note-missing", REGISTRY, r'"new default; A/B against off owed before main; move the shader disk cache away when changing the mode"', '""'),
    # native_form_bits (docs/native-shader-gaps.md S16.14).
    ("form-bits-default-refuse", REGISTRY, r'kNativeFormBitsModes, 0,', 'kNativeFormBitsModes, 1,'),
    ("form-bits-projection-reversed", REGISTRY, r'Sel\(resolution, "native_form_bits"\)\.mode == 0;', 'Sel(resolution, "native_form_bits").mode != 0;'),
    ("form-bits-projection-reads-float-arm", REGISTRY, r'Sel\(resolution, "native_form_bits"\)\.mode == 0;', 'Sel(resolution, "texture_handle_float_arm").mode == 0;'),
    ("form-bits-warn-classified-compat", REGISTRY, r'\{"warn", "experimental",', '{"warn", "compat",'),
    ("form-bits-mitigation-note-missing", REGISTRY, r'"mitigation: a native instruction with a bit or field its form does not model is lowered as the form it "\s*"matches and a warning names it; move the shader disk cache away when changing the mode"', '""'),
    # native_acquire_fences (docs/speed-round.md V1.2), the registry entry; idle by default since draw-path-plan.md 32.215.
    ("acquire-fences-default-quiet", REGISTRY, r'kNativeAcquireFencesModes, 0,', 'kNativeAcquireFencesModes, 2,'),
    ("acquire-fences-projection-idle-is-quiet", REGISTRY, r'Sel\(resolution, "native_acquire_fences"\)\.mode == 0   \? NativeAcquireFences::Idle', 'Sel(resolution, "native_acquire_fences").mode == 2   ? NativeAcquireFences::Idle'),
    ("acquire-fences-projection-reads-compute-order", REGISTRY, r'Sel\(resolution, "native_acquire_fences"\)\.mode == 1 \? NativeAcquireFences::Force', 'Sel(resolution, "native_gpu_time").mode == 1 ? NativeAcquireFences::Force'),
    # V9.1: the mode quiet.
    ("acquire-fences-default-force", REGISTRY, r'kNativeAcquireFencesModes, 0,', 'kNativeAcquireFencesModes, 1,'),
    ("acquire-fences-projection-quiet-is-force", REGISTRY, r': NativeAcquireFences::Quiet;', ': NativeAcquireFences::Force;'),
    ("acquire-fences-quiet-classified-compat", REGISTRY, r'\{"quiet", "experimental",', '{"quiet", "compat",'),
    ("acquire-fences-quiet-note-missing", REGISTRY, r'"mitigation: no forced fence wait at an unmet acquire when no fence work is pending \(nothing to deliver\); the "\n     "default until draw-path-plan\.md 32\.215, and what idle is in effect as where read traps do not arm"', '""'),
    # The order of the modes is their meaning (the projection reads indices): quiet moved before force.
    ("acquire-fences-quiet-before-force", REGISTRY,
     r'    \{"force", "compat", ""\},\n    \{"quiet", "experimental",\n     "mitigation: no forced fence wait at an unmet acquire when no fence work is pending \(nothing to deliver\); the "\n     "default until draw-path-plan\.md 32\.215, and what idle is in effect as where read traps do not arm"\},\n',
     '    {"quiet", "experimental",\n     "mitigation: no forced fence wait at an unmet acquire when no fence work is pending (nothing to deliver); the "\n     "default until draw-path-plan.md 32.215, and what idle is in effect as where read traps do not arm"},\n    {"force", "compat", ""},\n'),
    ("acquire-fences-idle-classified-compat", REGISTRY, r'\{"idle", "experimental",\n     "default since', '{"idle", "compat",\n     "default since'),
    ("acquire-fences-note-missing", REGISTRY, r'"default since draw-path-plan\.md 32\.215: in effect only on native channels with native_read_back other than fence "\n     "\(read traps deliver GPU-written data\); elsewhere in effect as quiet, as without traps the data arrives late "\n     "\(Ocarina: the brightness varies\)"', '""'),
    # vk_pipeline_cache (docs/speed-round.md V3.1 item 4), the registry entry.
    ("pipeline-cache-default-app", REGISTRY, r'kVkPipelineCacheModes, 0,', 'kVkPipelineCacheModes, 1,'),
    ("pipeline-cache-projection-auto-is-app", REGISTRY, r'Sel\(resolution, "vk_pipeline_cache"\)\.mode == 0 \?', 'Sel(resolution, "vk_pipeline_cache").mode == 1 ?'),
    ("pipeline-cache-auto-classified-compat", REGISTRY, r'\{"auto", "experimental",\n', '{"auto", "compat",\n'),
    # gpu_written_lists (docs/gpu-produced-data-plan.md 15.13 step 7), the registry entry.
    ("gpu-lists-default-off", REGISTRY, r'kGpuWrittenListsModes, 2,', 'kGpuWrittenListsModes, 1,'),
    ("gpu-lists-default-cut", REGISTRY, r'kGpuWrittenListsModes, 2,', 'kGpuWrittenListsModes, 0,'),
    ("gpu-lists-indirect-note-missing", REGISTRY, r'"default since draw-path-plan\.md 32\.215, SL-5: cut, with the entries of the kinds it carries not read back \(only "\n     "the Vulkan backend carries them; elsewhere they fall back to cut, counted\)"', '""'),
    ("gpu-lists-projection-inverted", REGISTRY, r'Sel\(resolution, "gpu_written_lists"\)\.mode != 1;', 'Sel(resolution, "gpu_written_lists").mode == 1;'),
    ("gpu-lists-projection-reads-pipeline-cache", REGISTRY, r'Sel\(resolution, "gpu_written_lists"\)\.mode != 1;', 'Sel(resolution, "vk_pipeline_cache").mode != 1;'),
    ("gpu-lists-indirect-projection-reads-cut", REGISTRY, r'Sel\(resolution, "gpu_written_lists"\)\.mode == 2;', 'Sel(resolution, "gpu_written_lists").mode == 0;'),
    ("gpu-lists-cut-classified-compat", REGISTRY, r'\{"cut", "experimental",\n', '{"cut", "compat",\n'),
    ("gpu-lists-cut-named-exact", REGISTRY, r'\{"cut", "experimental",\n', '{"exact", "experimental",\n'),
    # held_write_answer (docs/draw-path-plan.md 11), the registry entry.
    ("held-answer-default-lock", REGISTRY, r'kHeldWriteAnswerModes, 1,', 'kHeldWriteAnswerModes, 0,'),
    ("held-answer-default-registered", REGISTRY, r'kHeldWriteAnswerModes, 1,', 'kHeldWriteAnswerModes, 2,'),
    ("held-answer-projection-inverted", REGISTRY, r'held_write_answer != HeldWriteAnswer::Lock;', 'held_write_answer == HeldWriteAnswer::Lock;'),
    ("held-answer-projection-reads-lists", REGISTRY, r'static_cast<HeldWriteAnswer>\(Sel\(resolution, "held_write_answer"\)\.mode\);', 'static_cast<HeldWriteAnswer>(Sel(resolution, "gpu_written_lists").mode);'),
    ("held-answer-enum-order-swapped", REGISTRY, r'enum class HeldWriteAnswer : std::uint8_t \{ Lock = 0, Mirror = 1, Registered = 2 \};', 'enum class HeldWriteAnswer : std::uint8_t { Lock = 0, Registered = 1, Mirror = 2 };'),
    ("held-answer-mirror-classified-compat", REGISTRY, r'\{"mirror", "experimental",', '{"mirror", "compat",'),
    ("held-answer-registered-classified-compat", REGISTRY, r'\{"registered", "experimental",', '{"registered", "compat",'),
    ("held-answer-mirror-note-missing", REGISTRY, r'"new default: a held answer comes from a lock-free page bitmap of GPU-modified registered non-list pages; "\n     "A/B against lock owed before main"', '""'),
    # held_write_answer (docs/draw-path-plan.md 11), the pure plan of the guest thread.
    ("hwa-mirror-read-in-lock-mode", HWA, re.escape("    if (policy_mirror) {\n        switch"), "    if (policy_mirror || true) {\n        switch"),
    ("hwa-covered-still-asks-the-lock", HWA, re.escape("case HeldMirrorAnswer::Covered:\n            return {.ask_locked = false, .remember_page = false};"), "case HeldMirrorAnswer::Covered:\n            return {.ask_locked = true, .remember_page = false};"),
    ("hwa-mirror-remembers-the-page", HWA, re.escape("case HeldMirrorAnswer::NotCovered:\n            return {.ask_locked = true, .remember_page = false};"), "case HeldMirrorAnswer::NotCovered:\n            return {.ask_locked = true, .remember_page = true};"),
    ("hwa-mirror-uses-the-last-page", HWA, re.escape("case HeldMirrorAnswer::NotCovered:\n            return {.ask_locked = true, .remember_page = false};"), "case HeldMirrorAnswer::NotCovered:\n            return {.ask_locked = !same_page_as_last_held, .remember_page = false};"),
    ("hwa-lock-ignores-the-last-page", HWA, re.escape("return {.ask_locked = !same_page_as_last_held, .remember_page = true};"), "return {.ask_locked = !same_page_as_last_held || true, .remember_page = true};"),
    ("hwa-lock-forgets-the-page", HWA, re.escape("return {.ask_locked = !same_page_as_last_held, .remember_page = true};"), "return {.ask_locked = !same_page_as_last_held, .remember_page = false};"),
    ("hwa-no-mirror-treated-as-not-covered", HWA, re.escape("case HeldMirrorAnswer::NoMirror:\n            break;"), "case HeldMirrorAnswer::NoMirror:\n            return {.ask_locked = true, .remember_page = false};"),
    # macro_memory_reads (docs/draw-path-plan.md 14), the registry entry.
    ("macro-reads-default-drain", REGISTRY, r'kMacroMemoryReadsModes, 2,', 'kMacroMemoryReadsModes, 0,'),
    ("macro-reads-default-verify", REGISTRY, r'kMacroMemoryReadsModes, 2,', 'kMacroMemoryReadsModes, 1,'),
    ("macro-reads-projection-verify-as-snapshot", REGISTRY, r'Sel\(resolution, "macro_memory_reads"\)\.mode == 1 \? MacroMemoryReads::Verify', 'Sel(resolution, "macro_memory_reads").mode == 1 ? MacroMemoryReads::Snapshot'),
    ("macro-reads-projection-reads-held", REGISTRY, r'Sel\(resolution, "macro_memory_reads"\)\.mode == 0   \?', 'Sel(resolution, "held_write_answer").mode == 0   ?'),
    ("macro-reads-snapshot-note-missing", REGISTRY, r'"new default: a macro memory read is answered without the drain when nothing sent since the last drained read can have "\n     "changed it; A/B against drain and verify on the other three games owed before main"', '""'),
    ("macro-reads-snapshot-classified-compat", REGISTRY, r'\{"snapshot", "experimental",', '{"snapshot", "compat",'),
    ("macro-reads-verify-note-missing", REGISTRY, r'"experiment: the front decides each macro memory read as snapshot would, but still drains and returns the drained "\n     "words; differences are counted"', '""'),
    # diag_ceiling (docs/critical-path-study.md 10.3), the registry entry and the pure decisions.
    ("dce-default-early-no-flush", REGISTRY, r'kDiagCeilingModes, 0,', 'kDiagCeilingModes, 1,'),
    ("dce-mode-classified-compat", REGISTRY, r'\{"early-no-flush", "experimental",', '{"early-no-flush", "compat",'),
    ("dce-mode-named-underscore", REGISTRY, r'\{"early-no-flush", "experimental",', '{"early_no_flush", "experimental",'),
    ("dce-projection-reads-neighbour", REGISTRY, r'static_cast<DiagCeiling>\(Sel\(resolution, "diag_ceiling"\)\.mode\)', 'static_cast<DiagCeiling>(Sel(resolution, "native_gpu_time").mode)'),
    ("dce-off-skips-flush", DCE, r'return mode == Mode::EarlyNoFlush;\n\}\n\n/// Whether the site', 'return mode != Mode::EarlyNoFlush;\n}\n\n/// Whether the site'),
    ("dce-skips-list-flush-too", DCE, r'return other_flush \|\| \(early_wants_flush && !SkipsEarlyCopyFlush\(mode\)\);', 'return (other_flush || true) && early_wants_flush && !SkipsEarlyCopyFlush(mode);'),
    ("dce-early-flush-never-skipped", DCE, r'return other_flush \|\| \(early_wants_flush && !SkipsEarlyCopyFlush\(mode\)\);', 'return other_flush || (early_wants_flush && static_cast<int>(mode) < 100);'),
    ("dce-flush-ignores-early", DCE, r'return other_flush \|\| \(early_wants_flush && !SkipsEarlyCopyFlush\(mode\)\);', 'return other_flush || ((early_wants_flush || true) && !SkipsEarlyCopyFlush(mode));'),
    ("dce-counts-when-list-flushes", DCE, r'return early_wants_flush && !other_flush && SkipsEarlyCopyFlush\(mode\);', 'return early_wants_flush && SkipsEarlyCopyFlush(mode) && (other_flush || true);'),
    ("dce-counts-without-ask", DCE, r'return early_wants_flush && !other_flush && SkipsEarlyCopyFlush\(mode\);', 'return (early_wants_flush || true) && !other_flush && SkipsEarlyCopyFlush(mode);'),
    ("dce-counts-in-off", DCE, r'return early_wants_flush && !other_flush && SkipsEarlyCopyFlush\(mode\);', 'return early_wants_flush && !other_flush && static_cast<int>(mode) < 100;'),
    ("dce-name-wrong", DCE, r'return "early-no-flush";', 'return "early-flush";'),
    ("dce-enum-order-swapped", DCE, r'Off = 0, EarlyNoFlush = 1', 'Off = 1, EarlyNoFlush = 0'),
    # e2_samples_budget (docs/critical-path-study.md 10.37.2, 10.40), the registry entry and the projection.
    ("e2sb-default-zpass", REGISTRY, r'kE2SamplesBudgetModes, 2,', 'kE2SamplesBudgetModes, 1,'),
    ("e2sb-zpass-classified-compat", REGISTRY, r'\{"e2-2a", "experimental",', '{"e2-2a", "compat",'),
    ("e2sb-full-named-underscore", REGISTRY, r'\{"e2-2", "experimental",', '{"e2_2", "experimental",'),
    ("e2sb-full-note-missing", REGISTRY, r'"default since critical-path-study.md 10.125 P2, declared \(10.40\):[^}]*?owed before main"', '""'),
    ("e2sb-projection-reads-neighbour", REGISTRY, r'static_cast<E2SamplesBudget>\(Sel\(resolution, "e2_samples_budget"\)\.mode\)', 'static_cast<E2SamplesBudget>(Sel(resolution, "diag_ceiling").mode)'),
    ("e2sb-enum-order-swapped", REGISTRY, r'Off = 0, Zpass = 1, Full = 2', 'Off = 0, Zpass = 2, Full = 1'),
    # The retired e2_draw_path (docs/critical-path-study.md 10.55): an entry with its name back makes it a valid policy.
    ("retired-e2-draw-path-named", REGISTRY, r'Machine::Entry, 47> kEntries\{\{', 'Machine::Entry, 48> kEntries{{\n    {"e2_draw_path", kE2SamplesBudgetModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},'),
    # read_landing (docs/critical-path-study.md 10.163 LR1 and 10.171 item 2): batch is the default, entry the path of before.
    ("rl-default-entry", REGISTRY, r'kReadLandingModes, 1,', 'kReadLandingModes, 0,'),
    # download_lots (docs/critical-path-study.md 10.152 SB2): direct, the path of before, is the default.
    ("dlo-default-positional", REGISTRY, r'kDownloadLotsModes, 0,', 'kDownloadLotsModes, 1,'),
    # guest_read_protection (docs/critical-path-study.md 10.231 GR2): owner is the default.
    # cpu_write_buffer_notice (docs/critical-path-study.md 10.232 BW3): self is the default.
    ("cwbn-default-locked", REGISTRY, r'kCpuWriteBufferNoticeModes, 2,', 'kCpuWriteBufferNoticeModes, 0,'),
    ("cwbn-default-verify", REGISTRY, r'kCpuWriteBufferNoticeModes, 2,', 'kCpuWriteBufferNoticeModes, 1,'),
    ("cwbn-self-classified-compat", REGISTRY, r'\{"self", "experimental",\n     "relaxed, declared \(critical-path-study\.md 10\.232 BW3\)', '{"self", "compat",\n     "relaxed, declared (critical-path-study.md 10.232 BW3)'),
    ("cwbn-enum-order-swapped", REGISTRY, r'Locked = 0, Verify = 1, Self = 2', 'Locked = 0, Verify = 2, Self = 1'),
    ("cwbn-projection-reads-neighbour", REGISTRY, r'static_cast<CpuWriteBufferNotice>\(Sel\(resolution, "cpu_write_buffer_notice"\)\.mode\)', 'static_cast<CpuWriteBufferNotice>(Sel(resolution, "guest_read_protection").mode)'),
    ("grp-default-blanket", REGISTRY, r'kGuestReadProtectionModes, 1,', 'kGuestReadProtectionModes, 0,'),
    ("grp-default-verify", REGISTRY, r'kGuestReadProtectionModes, 1,', 'kGuestReadProtectionModes, 2,'),
    ("grp-projection-reads-neighbour", REGISTRY, r'static_cast<GuestReadProtection>\(Sel\(resolution, "guest_read_protection"\)\.mode\)', 'static_cast<GuestReadProtection>(Sel(resolution, "submit_in_packet").mode)'),
    ("grp-enum-order-swapped", REGISTRY, r'Blanket = 0, Owner = 1, Verify = 2 \};\n\nstruct Snapshot', 'Blanket = 0, Owner = 2, Verify = 1 };\n\nstruct Snapshot'),
    # submit_in_packet (docs/critical-path-study.md 10.152 SB3): off, the path of before, is the default.
    ("sip-default-on", REGISTRY, r'kSubmitInPacketModes, 0,', 'kSubmitInPacketModes, 1,'),
    ("sip-projection-reads-neighbour", REGISTRY, r'static_cast<SubmitInPacket>\(Sel\(resolution, "submit_in_packet"\)\.mode\)', 'static_cast<SubmitInPacket>(Sel(resolution, "download_lots").mode)'),
    ("dlo-projection-reads-neighbour", REGISTRY, r'static_cast<DownloadLots>\(Sel\(resolution, "download_lots"\)\.mode\)', 'static_cast<DownloadLots>(Sel(resolution, "posted_dispatch").mode)'),
    # posted_dispatch (docs/critical-path-study.md 10.153 DC3): off, the path of before, is the default.
    ("pd-default-on", REGISTRY, r'kPostedDispatchModes, 0,', 'kPostedDispatchModes, 1,'),
    ("pd-on-classified-compat", REGISTRY, r'\{"on", "experimental",\n     "relaxed, declared \(critical-path-study.md 10.153 DC3\)', '{"on", "compat",\n     "relaxed, declared (critical-path-study.md 10.153 DC3)'),
    ("pd-projection-reads-neighbour", REGISTRY, r'static_cast<PostedDispatch>\(Sel\(resolution, "posted_dispatch"\)\.mode\)', 'static_cast<PostedDispatch>(Sel(resolution, "read_landing").mode)'),
    # diag_skip (docs/draw-path-plan.md 16.1), the registry entry and the pure decisions.
    ("dsk-default-draws", REGISTRY, r'kDiagSkipModes, 0,', 'kDiagSkipModes, 2,'),
    ("dsk-draws-classified-compat", REGISTRY, r'\{"draws", "experimental",', '{"draws", "compat",'),
    ("dsk-draws-dispatches-named-plus", REGISTRY, r'\{"draws-dispatches", "experimental",', '{"draws_dispatches", "experimental",'),
    ("dsk-projection-reads-macro", REGISTRY, r'static_cast<DiagSkip>\(Sel\(resolution, "diag_skip"\)\.mode\)', 'static_cast<DiagSkip>(Sel(resolution, "macro_memory_reads").mode)'),
    ("dsk-projection-draws-as-calls", REGISTRY, r'static_cast<DiagSkip>\(Sel\(resolution, "diag_skip"\)\.mode\)', 'static_cast<DiagSkip>(Sel(resolution, "diag_skip").mode == 2 ? 1 : Sel(resolution, "diag_skip").mode)'),
    ("dsk-draws-note-missing", REGISTRY, r'"experiment: diagnostic only; Draw and DrawIndirect return at entry; the image is wrong on purpose"', '""'),
    ("dsk-call-skipped-in-draws", DSK, r'return mode == Mode::DrawCalls;', 'return mode == Mode::DrawCalls || mode == Mode::Draws;'),
    ("dsk-call-not-skipped", DSK, r'return mode == Mode::DrawCalls;', 'return mode == Mode::DrawCalls && false;'),
    ("dsk-draw-skipped-in-calls", DSK, r'return mode == Mode::Draws \|\| mode == Mode::DrawsDispatches;', 'return mode != Mode::Off;'),
    ("dsk-draw-not-skipped-with-dispatches", DSK, r'return mode == Mode::Draws \|\| mode == Mode::DrawsDispatches;', 'return mode == Mode::Draws;'),
    ("dsk-entry-lends-skipped-draws", DSK, r'return SkipsDraw\(mode\);', 'return SkipsDraw(mode) && false;'),
    ("dsk-entry-skips-draw-calls", DSK, r'return SkipsDraw\(mode\);', 'return mode != Mode::Off;'),
    ("dsk-dispatch-skipped-in-draws", DSK, r'return mode == Mode::DrawsDispatches;', 'return mode == Mode::Draws || mode == Mode::DrawsDispatches;'),
    ("dsk-dispatch-not-skipped", DSK, r'return mode == Mode::DrawsDispatches;', 'return mode == Mode::DrawsDispatches && false;'),
    ("dsk-enum-order-swapped", DSK, r'DrawCalls = 1, Draws = 2,', 'DrawCalls = 2, Draws = 1,'),
    ("dsk-raw-upload-ignores-found", DSK, r'return !display_image_found && SkipsDraw\(mode\);', 'return SkipsDraw(mode) && (display_image_found || true);'),
    ("dsk-raw-upload-inverted-found", DSK, r'return !display_image_found && SkipsDraw\(mode\);', 'return display_image_found && SkipsDraw(mode);'),
    ("dsk-raw-upload-skipped-in-draw-calls", DSK, r'return !display_image_found && SkipsDraw\(mode\);', 'return !display_image_found && mode != Mode::Off;'),
    ("dsk-raw-upload-never-skipped", DSK, r'return !display_image_found && SkipsDraw\(mode\);', 'return !display_image_found && SkipsDraw(mode) && false;'),
    ("dsk-note-empty-for-draws", DSK, r'return SkipsDraw\(mode\) \?', 'return (SkipsDraw(mode) && false) ?'),
    ("dsk-note-for-draw-calls", DSK, r'return SkipsDraw\(mode\) \?', 'return mode != Mode::Off ?'),
    ("dsk-name-draws-wrong", DSK, r'return "draws";', 'return "draw";'),
    ("dsk-what-draws-wrong", DSK, r'return "Draw and DrawIndirect return at entry";', 'return "Draw returns at entry";'),
    # guest_counter_read (docs/draw-path-plan.md 19.1), the registry entry and the projection.
    ("gcr-default-fenced", REGISTRY, r'kGuestCounterReadModes, 0,', 'kGuestCounterReadModes, 1,'),
    ("gcr-plain-classified-compat", REGISTRY, r'\{"plain", "experimental", "new default; A/B against fenced owed before main"\},', '{"plain", "compat", ""},'),
    ("gcr-projection-inverted", REGISTRY, r'Sel\(resolution, "guest_counter_read"\)\.mode == 0;', 'Sel(resolution, "guest_counter_read").mode == 1;'),
    ("gcr-projection-reads-draw-shortcuts", REGISTRY, r'Sel\(resolution, "guest_counter_read"\)\.mode == 0;', 'Sel(resolution, "native_gpu_time").mode == 0;'),
    ("gcr-inline-restored", REGISTRY, r'std::array<Machine::Mode, 2> kGuestCounterReadModes\{\{\n    \{"plain", "experimental", "new default; A/B against fenced owed before main"\},\n    \{"fenced", "compat", ""\},\n\}\};', 'std::array<Machine::Mode, 3> kGuestCounterReadModes{{\n    {"plain", "experimental", "new default; A/B against fenced owed before main"},\n    {"fenced", "compat", ""},\n    {"inline", "experimental", ""},\n}};'),
    ("gcr-mode-order-swapped", REGISTRY, r'\{"plain", "experimental", "new default; A/B against fenced owed before main"\},\n    \{"fenced", "compat", ""\},', '{"fenced", "compat", ""},\n    {"plain", "experimental", "new default; A/B against fenced owed before main"},'),
    # gpu_list_reads (docs/gpu-produced-data-plan.md 15.59), the registry entry and the projection.
    ("glr-default-entry", REGISTRY, r'kGpuListReadsModes, 2,', 'kGpuListReadsModes, 0,'),
    ("glr-auto-classified-compat", REGISTRY, r'\{"auto", "experimental", "new default: per cut', '{"auto", "compat", "new default: per cut'),
    ("glr-auto-projected-as-cut", REGISTRY, r': GpuListReads::Auto;', ': GpuListReads::Verify;'),
    ("glr-verify-classified-compat", REGISTRY, r'\{"verify", "experimental", "experiment: decides as cut', '{"verify", "compat", "experiment: decides as cut'),
    ("glr-projection-inverted", REGISTRY, r'Sel\(resolution, "gpu_list_reads"\)\.mode == 0 ', 'Sel(resolution, "gpu_list_reads").mode == 1 '),
    ("glr-projection-reads-draw-sides", REGISTRY, r'Sel\(resolution, "gpu_list_reads"\)\.mode == 0 ', 'Sel(resolution, "native_gpu_time").mode == 0 '),
    # superseded_targets (docs/gpu-contract-inventory.md 7.10.37), the registry entry and the projection.
    ("sst-default-keep", REGISTRY, r'kSupersededTargetsModes, 0,', 'kSupersededTargetsModes, 1,'),
    ("sst-projection-inverted", REGISTRY, r'superseded_targets_sweep = Sel\(resolution, "superseded_targets"\)\.mode == 0;', 'superseded_targets_sweep = Sel(resolution, "superseded_targets").mode == 1;'),
    ("sst-projection-reads-gpu-list-reads", REGISTRY, r'superseded_targets_sweep = Sel\(resolution, "superseded_targets"\)\.mode == 0;', 'superseded_targets_sweep = Sel(resolution, "gpu_list_reads").mode == 0;'),
    ("sst-sweep-classified-compat", REGISTRY, r'\{"sweep", "experimental",', '{"sweep", "compat",'),
    ("sst-mitigation-note-missing", REGISTRY, r'"mitigation: bytes of a superseded render target are not written back; a read of them through the GPU caches or "\n     "as a command logs an error"', '""'),
    # collector_reach (docs/gpu-contract-inventory.md 7.10.43, VM-1), the registry entry and the projection.
    ("cr-default-legacy", REGISTRY, r'kCollectorReachModes, 0,', 'kCollectorReachModes, 1,'),
    ("cr-projection-inverted", REGISTRY, r'collector_reach_skip_free = Sel\(resolution, "collector_reach"\)\.mode == 0;', 'collector_reach_skip_free = Sel(resolution, "collector_reach").mode == 1;'),
    ("cr-projection-reads-geometry-bind-memo", REGISTRY, r'collector_reach_skip_free = Sel\(resolution, "collector_reach"\)\.mode == 0;', 'collector_reach_skip_free = Sel(resolution, "native_gpu_time").mode == 0;'),
    ("cr-skip-free-classified-compat", REGISTRY, r'\{"skip-free", "experimental",', '{"skip-free", "compat",'),
    ("cr-mitigation-note-missing", REGISTRY, r'"mitigation: the collector\'s pass does not spend its cap of images looked at on images it may not take, and a cap "', '"the collector\'s pass does not spend its cap of images looked at on images it may not take, and a cap "'),
    # render_thread (docs/draw-path-plan.md 29, PD-2 E2), the registry entry and the projection.
    ("rth-default-off", REGISTRY, r'kRenderThreadModes, 1,', 'kRenderThreadModes, 0,'),
    ("rth-on-note-missing", REGISTRY, r'"default since draw-path-plan\.md 32\.215, relaxed, declared: plain draws posted to the render "\n\s*"thread, the rest lent; reads ahead of the stream counted; Vulkan only \(elsewhere it runs as "\n\s*"off, said in the log\)"', '""'),
    ("rth-projection-on-as-off", REGISTRY, r'Sel\(resolution, "render_thread"\)\.mode == 1 \? RenderThread::On : RenderThread::Off', 'Sel(resolution, "render_thread").mode == 1 ? RenderThread::Off : RenderThread::On'),
    ("rth-projection-reads-neighbour", REGISTRY, r'Sel\(resolution, "render_thread"\)\.mode == 1 \? RenderThread::On', 'Sel(resolution, "gpu_thread_placement").mode == 1 ? RenderThread::On'),
    ("rth-on-classified-compat", REGISTRY, r'\{"on", "experimental", "default since draw-path-plan.md 32.215, relaxed, declared: plain draws posted', '{"on", "compat", "default since draw-path-plan.md 32.215, relaxed, declared: plain draws posted'),
    # capture_compat (docs/measurement.md 5), the registry entry, projection and Snapshot overrides.
    ("cc-default-on", REGISTRY, r'kCaptureCompatModes, 0,', 'kCaptureCompatModes, 1,'),
    ("cc-projection-always-off", REGISTRY, r'const bool capture_compat = Sel\(resolution, "capture_compat"\)\.mode == 1;', 'const bool capture_compat = false;'),
    ("cc-keeps-render-thread", REGISTRY, r'!capture_compat && Sel\(resolution, "render_thread"\)\.mode == 1 \? RenderThread::On', 'Sel(resolution, "render_thread").mode == 1 ? RenderThread::On'),
    ("cc-keeps-gpu-thread-pin", REGISTRY, r'const bool gpu_thread_placement_pin = !capture_compat && Sel\(resolution, "gpu_thread_placement"\)\.mode == 1;', 'const bool gpu_thread_placement_pin = Sel(resolution, "gpu_thread_placement").mode == 1;'),
    ("cc-on-classified-compat", REGISTRY, r'\{"on", "experimental",\n     "diagnostic: disables fastmem,', '{"on", "compat",\n     "diagnostic: disables fastmem,'),
    # macro_query_reads (docs/draw-path-plan.md 32.20 item 3, PD2-E5-M1), the registry entry and the projection.
    ("mqr-default-stale", REGISTRY, r'kMacroQueryReadsModes, 0,', 'kMacroQueryReadsModes, 1,'),
    ("mqr-projection-always-exact", REGISTRY, r'const bool macro_query_reads_stale = Sel\(resolution, "macro_query_reads"\)\.mode == 1;', 'const bool macro_query_reads_stale = false;'),
    ("mqr-projection-reads-capture-compat", REGISTRY, r'const bool macro_query_reads_stale = Sel\(resolution, "macro_query_reads"\)\.mode == 1;', 'const bool macro_query_reads_stale = Sel(resolution, "capture_compat").mode == 1;'),
    ("mqr-stale-classified-compat", REGISTRY, r'\{"stale", "experimental",', '{"stale", "compat",'),
    ("mqr-note-missing", REGISTRY, r'"selectable, relaxed, declared \(the default from draw-path-plan\.md 32\.215 to 2026-11-29; the Ocarina flickers with it, "\n     "critical-path-study\.md 10\.83\): a macro\'s read of a counter report does not catch the "\n     "render thread up when only reports touched its page \(render_thread=on; inactive otherwise, said in the log\); "\n     "counted"', '""'),
    ("mqr-forced-by-render-thread", REGISTRY, r'const bool macro_query_reads_stale = Sel\(resolution, "macro_query_reads"\)\.mode == 1;', 'const bool macro_query_reads_stale = Sel(resolution, "macro_query_reads").mode == 1 || Sel(resolution, "render_thread").mode == 1;'),
    # exact_query_flush and payload_query_on_engine (docs/critical-path-study.md 10.125 P1), the registry entries and the
    # projections.
    ("eqf-default-off", REGISTRY, r'kExactQueryFlushModes, 1,', 'kExactQueryFlushModes, 0,'),
    ("eqf-on-classified-compat", REGISTRY, r'\{"on", "experimental",\n     "default since critical-path-study\.md 10\.125 P1, relaxed, declared \(10\.108\): a guest', '{"on", "compat",\n     "default since critical-path-study.md 10.125 P1, relaxed, declared (10.108): a guest'),
    ("eqf-verify-named-check", REGISTRY, r'\{"verify", "experimental",\n     "diagnostic: the full flush', '{"check", "experimental",\n     "diagnostic: the full flush'),
    ("eqf-projection-reads-neighbour", REGISTRY, r'static_cast<ExactQueryFlush>\(Sel\(resolution, "exact_query_flush"\)\.mode\)', 'static_cast<ExactQueryFlush>(Sel(resolution, "uniform_keep_reuse").mode)'),
    ("eqf-enum-order-swapped", REGISTRY, r'ExactQueryFlush : std::uint8_t \{ Off = 0, On = 1, Verify = 2 \}', 'ExactQueryFlush : std::uint8_t { Off = 0, On = 2, Verify = 1 }'),
    ("uk-default-on", REGISTRY, r'kUniformKeepReuseModes, 3,', 'kUniformKeepReuseModes, 0,'),
    ("poe-default-off", REGISTRY, r'kPayloadQueryOnEngineModes, 3,', 'kPayloadQueryOnEngineModes, 0,'),
    ("poe-on-note-missing", REGISTRY, r'"default from critical-path-study\.md 10\.125 P1 until 10\.259, relaxed, declared \(10\.108\): a Payload report clear "\n     "of the render thread\'s work runs on the engine\'s thread without a catch-up \(needs exact_query_flush other than off "\n     "and render_thread=on; inactive otherwise, said in the log\); counted"', '""'),
    ("poe-projection-always-off", REGISTRY, r'static_cast<PayloadQueryOnEngine>\(Sel\(resolution, "payload_query_on_engine"\)\.mode\)', 'PayloadQueryOnEngine::Off'),
    ("poe-projection-reads-exact", REGISTRY, r'static_cast<PayloadQueryOnEngine>\(Sel\(resolution, "payload_query_on_engine"\)\.mode\)', 'static_cast<PayloadQueryOnEngine>(Sel(resolution, "exact_query_flush").mode)'),
    # docs/critical-path-study.md 10.133 P1-B1: payload_query_on_engine's verify mode.
    ("poe-verify-classified-compat", REGISTRY, r'\{"verify", "experimental",\n     "diagnostic: the path of off, each report on would run', '{"verify", "compat",\n     "diagnostic: the path of off, each report on would run'),
    ("poe-verify-named-check", REGISTRY, r'\{"verify", "experimental",\n     "diagnostic: the path of off, each report on would run', '{"check", "experimental",\n     "diagnostic: the path of off, each report on would run'),
    ("poe-enum-order-swapped", REGISTRY, r'PayloadQueryOnEngine : std::uint8_t \{ Off = 0, On = 1, Verify = 2, Fence = 3 \}', 'PayloadQueryOnEngine : std::uint8_t { Off = 0, On = 2, Verify = 1, Fence = 3 }'),
    # docs/critical-path-study.md 10.129 Q1, 10.259: payload_query_on_engine's fence mode, default since 10.259.
    ("poe-fence-classified-compat", REGISTRY, r'\{"fence", "experimental",\n     "default since critical-path-study\.md 10\.259, relaxed, declared \(10\.129 Q1\)', '{"fence", "compat",\n     "default since critical-path-study.md 10.259, relaxed, declared (10.129 Q1)'),
    ("poe-fence-named-check", REGISTRY, r'\{"fence", "experimental",\n     "default since critical-path-study\.md 10\.259, relaxed, declared \(10\.129 Q1\)', '{"check", "experimental",\n     "default since critical-path-study.md 10.259, relaxed, declared (10.129 Q1)'),
    ("poe-fence-note-missing", REGISTRY, r'"default since critical-path-study\.md 10\.259, relaxed, declared \(10\.129 Q1\): on, and a Payload report with a fence "\n     "runs on the engine\'s thread without a catch-up too, with the fences not delayed and coalesced_signal_wait=none "\n     "\(needs what on needs; inactive for the fences otherwise, said in the log\); counted"', '""'),
    ("poe-fence-enum-value", REGISTRY, r'PayloadQueryOnEngine : std::uint8_t \{ Off = 0, On = 1, Verify = 2, Fence = 3 \}', 'PayloadQueryOnEngine : std::uint8_t { Off = 0, On = 1, Verify = 2, Fence = 4 }'),
    # list_cut_render_wait (docs/critical-path-study.md 10.129 N1), the registry entry and the projection.
    ("lcrw-default-mark", REGISTRY, r'kListCutRenderWaitModes, 0,', 'kListCutRenderWaitModes, 1,'),
    ("lcrw-mark-classified-compat", REGISTRY, r'\{"mark", "experimental",', '{"mark", "compat",'),
    ("lcrw-mark-note-missing", REGISTRY, r'"relaxed, declared \(critical-path-study\.md 10\.129 N1\): a list cut waits for the render thread only up to its last "\n     "packet that writes guest memory \(render_thread=on; inactive otherwise, said in the log\)"', '""'),
    ("lcrw-projection-reads-neighbour", REGISTRY, r'static_cast<ListCutRenderWait>\(Sel\(resolution, "list_cut_render_wait"\)\.mode\)', 'static_cast<ListCutRenderWait>(Sel(resolution, "exact_query_flush").mode)'),
    ("lcrw-enum-order-swapped", REGISTRY, r'ListCutRenderWait : std::uint8_t \{ All = 0, Mark = 1, Verify = 2 \}', 'ListCutRenderWait : std::uint8_t { All = 0, Mark = 2, Verify = 1 }'),
    # list_cut_target (docs/critical-path-study.md 10.129 N2), the registry entry and the projection.
    ("lct-default-writer", REGISTRY, r'kListCutTargetModes, 0,', 'kListCutTargetModes, 1,'),
    ("lct-writer-classified-compat", REGISTRY, r'\{"writer", "experimental",', '{"writer", "compat",'),
    ("lct-writer-note-missing", REGISTRY, r'"relaxed, declared \(critical-path-study\.md 10\.129 N2\): a list cut waits for the back only up to the last entry "\n     "that may write guest memory through the GPU"', '""'),
    ("lct-projection-reads-neighbour", REGISTRY, r'static_cast<ListCutTarget>\(Sel\(resolution, "list_cut_target"\)\.mode\)', 'static_cast<ListCutTarget>(Sel(resolution, "list_cut_render_wait").mode)'),
    ("lct-enum-order-swapped", REGISTRY, r'ListCutTarget : std::uint8_t \{ Sync = 0, Writer = 1, Verify = 2 \}', 'ListCutTarget : std::uint8_t { Sync = 0, Writer = 2, Verify = 1 }'),
    # posted_blit (docs/critical-path-study.md 10.129 B1 and 10.251/10.257 P2-B), the registry entry and the projection.
    ("pb-default-off", REGISTRY, r'kPostedBlitModes, 1,', 'kPostedBlitModes, 0,'),
    ("pb-on-classified-compat", REGISTRY, r'\{"on", "experimental",\n     "default since critical-path-study\.md 10\.163 item 5', '{"on", "compat",\n     "default since critical-path-study.md 10.163 item 5'),
    ("pb-on-note-missing", REGISTRY, r'"default since critical-path-study\.md 10\.163 item 5, relaxed, declared \(10\.129 B1\)[^}]*?owed before main"', '""'),
    ("pb-projection-reads-neighbour", REGISTRY, r'static_cast<PostedBlit>\(Sel\(resolution, "posted_blit"\)\.mode\)', 'static_cast<PostedBlit>(Sel(resolution, "list_cut_target").mode)'),
    ("pb-enum-order-swapped", REGISTRY, r'PostedBlit : std::uint8_t \{ Off = 0, On = 1, Verify = 2, ProvenVerify = 3, Proven = 4 \}', 'PostedBlit : std::uint8_t { Off = 0, On = 2, Verify = 1, ProvenVerify = 3, Proven = 4 }'),
    ("pb-proven-verify-classified-compat", REGISTRY, r'\{"proven-verify", "experimental",', '{"proven-verify", "compat",'),
    ("pb-proven-classified-compat", REGISTRY, r'\{"proven", "experimental",', '{"proven", "compat",'),
    ("pb-proven-verify-enum-value", REGISTRY, r'PostedBlit : std::uint8_t \{ Off = 0, On = 1, Verify = 2, ProvenVerify = 3, Proven = 4 \}', 'PostedBlit : std::uint8_t { Off = 0, On = 1, Verify = 2, ProvenVerify = 4, Proven = 3 }'),
    ("pb-proven-enum-value", REGISTRY, r'PostedBlit : std::uint8_t \{ Off = 0, On = 1, Verify = 2, ProvenVerify = 3, Proven = 4 \}', 'PostedBlit : std::uint8_t { Off = 0, On = 1, Verify = 2, ProvenVerify = 3, Proven = 2 }'),
    # wfi_guest_sync (docs/critical-path-study.md 10.129 W1), the registry entry and the projection.
    ("wgs-default-refuse", REGISTRY, r'kWfiGuestSyncModes, 1,', 'kWfiGuestSyncModes, 0,'),
    ("wgs-carry-classified-compat", REGISTRY, r'\{"carry", "experimental",\n     "default since critical-path-study\.md 10\.163 item 5', '{"carry", "compat",\n     "default since critical-path-study.md 10.163 item 5'),
    ("wgs-carry-note-missing", REGISTRY, r'"default since critical-path-study\.md 10\.163 item 5, relaxed, declared \(10\.129 W1\)[^}]*?owed before main"', '""'),
    ("wgs-projection-reads-neighbour", REGISTRY, r'static_cast<WfiGuestSync>\(Sel\(resolution, "wfi_guest_sync"\)\.mode\)', 'static_cast<WfiGuestSync>(Sel(resolution, "posted_blit").mode)'),
    ("wgs-enum-order-swapped", REGISTRY, r'WfiGuestSync : std::uint8_t \{ Refuse = 0, Carry = 1, Verify = 2 \}', 'WfiGuestSync : std::uint8_t { Refuse = 0, Carry = 2, Verify = 1 }'),
    # coalesced_signal_wait (docs/critical-path-study.md 10.129 F1, 10.259), the registry entry and the projection.
    ("csw-default-catchup", REGISTRY, r'kCoalescedSignalWaitModes, 1,', 'kCoalescedSignalWaitModes, 0,'),
    ("csw-none-classified-compat", REGISTRY, r'\{"none", "experimental",\n     "default since critical-path-study\.md 10\.259, relaxed, declared \(10\.129 F1\)', '{"none", "compat",\n     "default since critical-path-study.md 10.259, relaxed, declared (10.129 F1)'),
    ("csw-none-note-missing", REGISTRY, r'"default since critical-path-study\.md 10\.259, relaxed, declared \(10\.129 F1\): a coalesced signal with the fences "\n     "not delayed does not catch the render thread up \(render_thread=on; inactive otherwise, said in the log\)"', '""'),
    ("csw-projection-reads-neighbour", REGISTRY, r'static_cast<CoalescedSignalWait>\(Sel\(resolution, "coalesced_signal_wait"\)\.mode\)', 'static_cast<CoalescedSignalWait>(Sel(resolution, "wfi_guest_sync").mode)'),
    ("csw-enum-order-swapped", REGISTRY, r'CoalescedSignalWait : std::uint8_t \{ Catchup = 0, None = 1 \}', 'CoalescedSignalWait : std::uint8_t { Catchup = 1, None = 0 }'),
    # posted_buffer_ops (docs/critical-path-study.md 10.133 B2), the registry entry and the projection.
    ("pbo-default-on", REGISTRY, r'kPostedBufferOpsModes, 0,', 'kPostedBufferOpsModes, 2,'),
    ("pbo-on-classified-compat", REGISTRY, r'\{"on", "experimental",\n     "relaxed, declared \(critical-path-study\.md 10\.133 B2\)', '{"on", "compat",\n     "relaxed, declared (critical-path-study.md 10.133 B2)'),
    ("pbo-staged-classified-compat", REGISTRY, r'\{"staged", "experimental",', '{"staged", "compat",'),
    ("pbo-on-note-missing", REGISTRY, r'"relaxed, declared \(critical-path-study\.md 10\.133 B2\): a DMA buffer copy or clear whose fences, guard and list pages "\n     "allow it is posted to the render thread instead of catching it up \(render_thread=on; inactive otherwise, said in the "\n     "log\)"', '""'),
    ("pbo-projection-reads-neighbour", REGISTRY, r'static_cast<PostedBufferOps>\(Sel\(resolution, "posted_buffer_ops"\)\.mode\)', 'static_cast<PostedBufferOps>(Sel(resolution, "posted_blit").mode)'),
    ("pbo-enum-order-swapped", REGISTRY, r'PostedBufferOps : std::uint8_t \{ Off = 0, Staged = 1, On = 2 \}', 'PostedBufferOps : std::uint8_t { Off = 0, Staged = 2, On = 1 }'),
    # cpu_write_texture_notice (docs/critical-path-study.md 10.133 T2), the registry entry and the projection.
    ("cwtn-default-locked", REGISTRY, r'kCpuWriteTextureNoticeModes, 1,', 'kCpuWriteTextureNoticeModes, 0,'),
    ("cwtn-map-classified-compat", REGISTRY, r'\{"map", "experimental",', '{"map", "compat",'),
    ("cwtn-verify-classified-compat", REGISTRY, r'\{"verify", "experimental",\n     "diagnostic: the path of locked', '{"verify", "compat",\n     "diagnostic: the path of locked'),
    ("cwtn-map-note-missing", REGISTRY, r'"relaxed, declared \(critical-path-study\.md 10\.133 T2\): a guest write whose pages the texture owner left quiet is "\n     "not told to the texture cache before the store, but tested again after it \(Vulkan only; the other renderers stay "\n     "locked\)"', '""'),
    ("cwtn-projection-reads-neighbour", REGISTRY, r'static_cast<CpuWriteTextureNotice>\(Sel\(resolution, "cpu_write_texture_notice"\)\.mode\)', 'static_cast<CpuWriteTextureNotice>(Sel(resolution, "posted_buffer_ops").mode)'),
    ("cwtn-enum-order-swapped", REGISTRY, r'CpuWriteTextureNotice : std::uint8_t \{ Locked = 0, Map = 1, Verify = 2 \}', 'CpuWriteTextureNotice : std::uint8_t { Locked = 0, Map = 2, Verify = 1 }'),
    # compute_sides (docs/critical-path-study.md 10.141 DC1), the registry entry and the projection.
    ("cs-default-split", REGISTRY, r'kComputeSidesModes, 0,', 'kComputeSidesModes, 1,'),
    ("cs-split-classified-compat", REGISTRY, r'\{"split", "experimental",', '{"split", "compat",'),
    ("cs-split-note-missing", REGISTRY, r'"diagnostic: a compute dispatch configures its buffer side whole before its texture side, on the same thread "\n     "\(critical-path-study\.md 10\.141 DC1; texel buffer pipelines stay joint, counted\)"', '""'),
    ("cs-projection-reads-neighbour", REGISTRY, r'static_cast<ComputeSides>\(Sel\(resolution, "compute_sides"\)\.mode\)', 'static_cast<ComputeSides>(Sel(resolution, "coalesced_signal_wait").mode)'),
    ("cs-enum-order-swapped", REGISTRY, r'ComputeSides : std::uint8_t \{ Joint = 0, Split = 1 \}', 'ComputeSides : std::uint8_t { Joint = 1, Split = 0 }'),
    # posted_fence (docs/critical-path-study.md 10.147 FN1), the registry entry and the projection.
    ("pf-default-on", REGISTRY, r'kPostedFenceModes, 0,', 'kPostedFenceModes, 1,'),
    ("pf-on-classified-compat", REGISTRY, r'\{"on", "experimental",\n     "relaxed, declared \(critical-path-study\.md 10\.147 FN1\)', '{"on", "compat",\n     "relaxed, declared (critical-path-study.md 10.147 FN1)'),
    ("pf-on-note-missing", REGISTRY, r'"relaxed, declared \(critical-path-study\.md 10\.147 FN1\): ReleaseFences\(false\) with the pending-coalesced mark off and "\n     "the render thread caught up is skipped on the back thread, with no catch-up and no fence manager call "\n     "\(render_thread=on; inactive otherwise, said in the log\)"', '""'),
    ("pf-projection-reads-neighbour", REGISTRY, r'static_cast<PostedFence>\(Sel\(resolution, "posted_fence"\)\.mode\)', 'static_cast<PostedFence>(Sel(resolution, "posted_blit").mode)'),
    ("pf-enum-order-swapped", REGISTRY, r'PostedFence : std::uint8_t \{ Off = 0, On = 1, Post = 2 \}', 'PostedFence : std::uint8_t { Off = 1, On = 0, Post = 2 }'),
    # posted_fence=post (docs/critical-path-study.md 10.176 FN2): the third mode, experimental, and its projection.
    ("pf-post-classified-compat", REGISTRY, r'\{"post", "experimental",', '{"post", "compat",'),
    ("pf-post-enum-as-on", REGISTRY, r'PostedFence : std::uint8_t \{ Off = 0, On = 1, Post = 2 \}', 'PostedFence : std::uint8_t { Off = 0, On = 1, Post = 1 }'),
    # HT3 (10.176, 10.259): staged is default since 10.259, lend selectable.
    ("htr-default-lend", REGISTRY, r'kHandleTableReadModes, 1,', 'kHandleTableReadModes, 0,'),
    ("htr-lend-classified-experimental", REGISTRY, r'kHandleTableReadModes\{\{\n    \{"lend", "compat", ""\}', 'kHandleTableReadModes{{\n    {"lend", "experimental", ""}'),
    ("htr-staged-classified-compat", REGISTRY, r'\{"staged", "experimental",\n     "default since critical-path-study\.md 10\.259: read GPU-written', '{"staged", "compat",\n     "default since critical-path-study.md 10.259: read GPU-written'),
    ("htr-projection-reads-neighbour", REGISTRY, r'static_cast<HandleTableRead>\(Sel\(resolution, "handle_table_read"\)\.mode\)', 'static_cast<HandleTableRead>(Sel(resolution, "posted_fence").mode)'),
    # uniform_keep_index (docs/critical-path-study.md 10.145 UB1), the registry entry and the projection.
    ("uki-default-page", REGISTRY, r'kUniformKeepIndexModes, 0,', 'kUniformKeepIndexModes, 1,'),
    ("uki-page-classified-compat", REGISTRY, r'\{"page", "experimental",', '{"page", "compat",'),
    ("uki-page-note-missing", REGISTRY, r'"a guest write looks up the uniform keeps it ends by the pages of the ledger\'s uniform keep owner instead of "\n     "testing every slot; an index in doubt sweeps \(critical-path-study\.md 10\.145 UB1; where keeps exist\)"', '""'),
    ("uki-projection-reads-neighbour", REGISTRY, r'static_cast<UniformKeepIndex>\(Sel\(resolution, "uniform_keep_index"\)\.mode\)', 'static_cast<UniformKeepIndex>(Sel(resolution, "posted_fence").mode)'),
    ("uki-enum-order-swapped", REGISTRY, r'UniformKeepIndex : std::uint8_t \{ Sweep = 0, Page = 1, Verify = 2 \}', 'UniformKeepIndex : std::uint8_t { Sweep = 0, Page = 2, Verify = 1 }'),
    ("uki-verify-classified-compat", REGISTRY, r'\{"verify", "experimental",\n     "diagnostic: the sweep decides', '{"verify", "compat",\n     "diagnostic: the sweep decides'),
    # render_marks (docs/critical-path-study.md 10.153 U4), the registry entry and the projection.
    ("rm-default-ledger", REGISTRY, r'kRenderMarksModes, 0,', 'kRenderMarksModes, 1,'),
    ("rm-ledger-classified-compat", REGISTRY, r'\{"ledger", "experimental",', '{"ledger", "compat",'),
    ("rm-projection-reads-neighbour", REGISTRY, r'static_cast<RenderMarks>\(Sel\(resolution, "render_marks"\)\.mode\)', 'static_cast<RenderMarks>(Sel(resolution, "uniform_keep_index").mode)'),
    ("rm-enum-order-swapped", REGISTRY, r'RenderMarks : std::uint8_t \{ Sticky = 0, Ledger = 1, Verify = 2 \}', 'RenderMarks : std::uint8_t { Sticky = 0, Ledger = 2, Verify = 1 }'),
    # gpu_thread_placement (docs/draw-path-plan.md 34), the registry entry, the projection and the pure plan.
    ("gtp-default-off", REGISTRY, r'kGpuThreadPlacementModes, 1,', 'kGpuThreadPlacementModes, 0,'),
    ("gtp-pin-note-missing", REGISTRY, r'"default since draw-path-plan\.md 32\.215: the GPU threads get a physical core each and the guest cores keep off them "\n     "\(Windows; elsewhere nothing is placed, said in the log\)"', '""'),
    ("gtp-projection-reads-front-publish", REGISTRY, r'Sel\(resolution, "gpu_thread_placement"\)\.mode == 1;', 'Sel(resolution, "native_gpu_time").mode == 1;'),
    ("gtp-pin-classified-compat", REGISTRY, r'\{"pin", "experimental",', '{"pin", "compat",'),
    ("gtp-plan-core-zero-allowed", GTP, r'if \(\(core\.mask & 1\) == 0 && gpu\.size\(\) < plan\.reserved\)', 'if (gpu.size() < plan.reserved)'),
    ("gtp-plan-no-guest-room", GTP, r'plan\.performance_cores < plan\.reserved \+ MinGuestCores', 'plan.performance_cores < plan.reserved'),
    ("gtp-plan-render-always", GTP, r'plan\.reserved = render_core \? 3 : 2;', 'plan.reserved = render_core ? 3 : 3;'),
    ("gtp-plan-render-mask-missing", GTP, r'plan\.render = render_core \? gpu\[2\] : 0;', 'plan.render = 0;'),
    ("gtp-plan-guest-keeps-render", GTP, r'plan\.guest = all & ~\(plan\.front \| plan\.back \| plan\.render\);', 'plan.guest = all & ~(plan.front | plan.back);'),
    ("gtp-plan-efficiency-as-performance", GTP, r'if \(core\.efficiency_class != fastest\) \{', 'if (false) {'),
    ("gtp-plan-guest-only-performance", GTP, r'        all \|= core\.mask;\n', '        all |= core.efficiency_class == fastest ? core.mask : 0;\n'),
    ("gtp-mask-back-as-front", GTP, r'    case Role::Back:\n        return plan\.back;', '    case Role::Back:\n        return plan.front;'),
    ("gtp-describe-no-outside", GTP, r'if \(topology\.logical_processors > group0\)', 'if (false)'),
    # acquire_answer (docs/draw-path-plan.md 27, C-3 relaxed), the registry entry and the projection.
    ("aan-default-drain", REGISTRY, r'kAcquireAnswerModes, 1,', 'kAcquireAnswerModes, 0,'),
    ("aan-projection-verify-as-noted", REGISTRY, r'Sel\(resolution, "acquire_answer"\)\.mode == 2 \? AcquireAnswer::Verify', 'Sel(resolution, "acquire_answer").mode == 2 ? AcquireAnswer::Noted'),
    ("aan-projection-reads-render-thread", REGISTRY, r'Sel\(resolution, "acquire_answer"\)\.mode == 1   \? AcquireAnswer::Noted', 'Sel(resolution, "render_thread").mode == 1   ? AcquireAnswer::Noted'),
    ("aan-noted-classified-compat", REGISTRY, r'\{"noted", "experimental",', '{"noted", "compat",'),
    ("aan-verify-note-missing", REGISTRY, r'"experiment: as drain, and what noted would answer is checked against the drained word; late, unlanded and wrong "\n\s*"answers are counted and logged"', '""'),
    # compute_write_order recipes and pending bit (docs/native-shader-gaps.md S16.44), the pure header.
    ("cwo-take-keeps-pending", CWO, r'        pending = false;\n', ''),
    ("cwo-note-dispatch-lost", CWO, r'        pending = true;\n', ''),
    ("cwo-take-without-dispatch", CWO, r'const bool take = pending;', 'const bool take = true;'),
    ("cwo-dispatch-no-indirect-stage", CWO, r'Stage::DrawIndirect \| Stage::ComputeShader,\n', 'Stage::ComputeShader,\n'),
    ("cwo-dispatch-dst-read-only", CWO, r'Access::MemoryWrite, Access::MemoryRead \| Access::MemoryWrite\};\n\n/// 2', 'Access::MemoryWrite, Access::MemoryRead};\n\n/// 2'),
    ("cwo-wfi-dst-read-only", CWO, r'Access::MemoryWrite,\s+Access::MemoryRead \| Access::MemoryWrite\};\n\n/// The "compute', 'Access::MemoryWrite, Access::MemoryRead};\n\n/// The "compute'),
    ("cwo-gct-without-transfer", CWO, r'AllGraphics \| ComputeShader \| Transfer;', 'AllGraphics | ComputeShader;'),
    ("cwo-compute-stage-value", CWO, r'ComputeShader = 0x00000800;', 'ComputeShader = 0x00000400;'),
    ("cwo-render-pass-src-access", CWO, r'Access::ShaderWrite,', 'Access::MemoryWrite,'),
    ("cwo-render-pass-dst-stage", CWO, r'Stage::AllGraphics, Access::ShaderWrite', 'Stage::AllCommands, Access::ShaderWrite'),
    # native_acquire_fences decision (docs/speed-round.md V1.2), the pure header.
    ("naf-acquire-forces-in-idle", NAF, r'case Mode::Idle:\n        return Action::Release;', 'case Mode::Idle:\n        return Action::Force;'),
    ("naf-acquire-nothing-in-idle", NAF, r'case Mode::Idle:\n        return Action::Release;', 'case Mode::Idle:\n        return Action::None;'),
    ("naf-busy-turn-acts", NAF, r'if \(mode != Mode::Idle \|\| !idle\) \{', '(void)idle; if (mode != Mode::Idle) {'),
    ("naf-force-acts-when-idle", NAF, r'if \(mode != Mode::Idle \|\| !idle\) \{', '(void)mode; if (!idle) {'),
    # V9.1: the quiet decision.
    ("naf-quiet-check-acts-when-idle", NAF, r'if \(mode != Mode::Idle \|\| !idle\) \{', 'if (mode == Mode::Force || !idle) {'),
    ("naf-quiet-always-forces", NAF, r'IsQuiet\(\*work\) \? Action::Release : Action::Force;', 'IsQuiet(*work) ? Action::Force : Action::Force;'),
    ("naf-quiet-pending-skips", NAF, r'IsQuiet\(\*work\) \? Action::Release : Action::Force;', 'IsQuiet(*work) ? Action::Release : Action::Release;'),
    ("naf-quiet-absent-is-quiet", NAF, r'return work && VideoCommon::FenceWaitStats::IsQuiet\(\*work\)', 'return (!work || VideoCommon::FenceWaitStats::IsQuiet(*work))'),
    ("naf-quiet-ignores-coalesced-rule", NAF, r'return work && VideoCommon::FenceWaitStats::IsQuiet\(\*work\)', 'return work && !work->coalesced_pending && VideoCommon::FenceWaitStats::IsQuiet(*work)'),
    ("naf-quiet-is-force", NAF, r'    case Mode::Quiet:\n        return work &&', '    case Mode::Quiet:\n        if (true) break;\n        return work &&'),
    ("naf-quiet-reads-nothing", NAF, r'return mode == Mode::Quiet;', '(void)mode; return false;'),
    ("naf-every-mode-reads", NAF, r'return mode == Mode::Quiet;', '(void)mode; return true;'),
    # docs/draw-path-plan.md 32.202: idle in effect only where read traps arm (EffectiveMode).
    ("naf-idle-ignores-read-back", NAF, r'if \(!read_back_traps\) \{', '(void)read_back_traps; if (false) {'),
    ("naf-idle-ignores-channel", NAF, r'if \(!native_channel\) \{', '(void)native_channel; if (false) {'),
    ("naf-idle-falls-back-to-force", NAF, r'return \{Mode::Quiet, Fallback::ReadBackFence\};', 'return {Mode::Force, Fallback::ReadBackFence};'),
    ("naf-fallback-reasons-swapped", NAF, r'return \{Mode::Quiet, Fallback::NotNative\};', 'return {Mode::Quiet, Fallback::ReadBackFence};'),
    ("naf-fallback-not-said", NAF, r'return \{Mode::Quiet, Fallback::ReadBackFence\};', 'return {Mode::Quiet, Fallback::None};'),
    ("naf-effective-changes-force", NAF, r'return \{mode, Fallback::None\};', 'return {mode == Mode::Force ? Mode::Quiet : mode, Fallback::None};'),
    ("naf-forces-every-idle-turn", NAF, r'            forced = true;\n', ''),
    ("naf-never-forces", NAF, r'if \(!forced\) \{', 'if (false) {'),
    ("naf-later-idle-turns-nothing", NAF, r'return Action::Release;\n    \}\n\n    \[\[nodiscard\]\] bool Forced', 'return Action::None;\n    }\n\n    [[nodiscard]] bool Forced'),
    ("naf-begin-keeps-forced", NAF, r'        forced = false;\n', ''),
    # vk_pipeline_cache decision and log line (docs/speed-round.md V3.1 item 4), the pure header.
    ("pco-amd-not-listed", PCO, r'driver_id == DriverIdNvidiaProprietary \|\| driver_id == DriverIdAmdProprietary', 'driver_id == DriverIdNvidiaProprietary'),
    ("pco-every-driver-keeps", PCO, r'return driver_id == DriverIdNvidiaProprietary \|\| driver_id == DriverIdAmdProprietary;', '(void)driver_id; return true;'),
    ("pco-auto-is-always-app", PCO, r'\(DriverKeepsOwnCache\(driver_id\) \? Mode::Driver : Mode::App\)', '((void)driver_id, Mode::App)'),
    ("pco-app-ignores-setting", PCO, r'effective == Mode::App && setting\}', '((void)setting, effective == Mode::App)}'),
    ("pco-driver-keeps-app-cache", PCO, r'effective == Mode::App && setting\}', 'setting}'),
    ("pco-log-says-policy-mode", PCO, r'text \+= Name\(decision\.effective\);', 'text += Name(mode);'),
    ("pco-log-no-reason", PCO, r'text \+= DriverKeepsOwnCache\(driver_id\) \? ", which keeps its own disk cache of built pipelines"\n\s*: ", not one of the NVIDIA and AMD proprietary drivers";', 'text += "";'),
    ("reverse-grain-projection", REGISTRY, r'grain.mode == 0 \? DirtyGrain::B4 : DirtyGrain::B64', 'grain.mode == 0 ? DirtyGrain::B64 : DirtyGrain::B4'),
    ("session-rereads", REGISTRY, r'static const Snapshot snapshot = Resolve\(ReadEnvironment\);', 'thread_local Snapshot snapshot; snapshot = Resolve(ReadEnvironment);'),
    ("session-private-per-TU", REGISTRY, r'\[\[nodiscard\]\] inline const Snapshot& Session\(\)', '[[nodiscard]] [[maybe_unused]] static const Snapshot& Session()'),
    ("wrong-effective-origin", MACHINE, r'Origin::Policy\s*\? "EDEN_POLICY"', 'Origin::Policy ? "default"'),
    ("wrong-classification", REGISTRY, r'"grain-4", "experimental"', '"grain-4", "compat"'),
    ("missing-mitigation-note", REGISTRY, r'HeldWriteGrainMitigationNote\(DirtyGrain::B4\)', '""'),
    ("error-as-info", MACHINE, r'\{Level::Error, "\[Policy\] EDEN_POLICY=', '{Level::Info, "[Policy] EDEN_POLICY='),
    ("omit-observed-variable", REGISTRY, r'"EDEN_FLUSH_DRAWS",', '"EDEN_OMITTED_FLUSH_DRAWS",'),
    ("observed-merge-alias-note-missing", REGISTRY, r'text \+= " \(retired alias: the held-write merge is always on; no effect\)";', '(void)text;'),
    ("observed-merge-alias-not-listed", REGISTRY, r'"EDEN_HELD_WRITE_MERGE",\n\}\};', '"EDEN_OMITTED_HELD_WRITE_MERGE",\n}};'),
    ("change-legacy-line", LEAF, r'held_write_grain = ', 'held_write_grain: ', 4),
    ("alias-announced-as-policy", MACHINE, r'Origin::Alias \? std::string\{entry.alias\}', 'Origin::Alias ? std::string{"EDEN_POLICY"}'),
    ("hide-rejected-alias-error", REGISTRY, r'lines = snapshot.resolution.problems;', 'lines;'),
    ("grain-wrapper-old-getenv", "core/gpu_dirty_memory_manager.h", r'return Policy::Session\(\).held_write_grain;', 'static const HeldWriteGrain old = ResolveHeldWriteGrain(std::getenv("EDEN_DIRTY_GRAIN")); return old;'),
    ("grain-value-wrapper-old-getenv", "core/gpu_dirty_memory_manager.h", r'return SessionHeldWriteGrain\(\).grain;', 'return ResolveHeldWriteGrain(std::getenv("EDEN_DIRTY_GRAIN")).grain;'),
    ("default-manager-bypasses-registry", "core/gpu_dirty_memory_manager.h", r'GPUDirtyMemoryManager\{SessionDirtyGrain\(\), SessionDirtyStats\(\)\}', 'GPUDirtyMemoryManager{DirtyGrain::B4, SessionDirtyStats()}'),

    # docs/draw-path-plan.md 32.215: the new base's default of acquire_equal.
    ("aeq-default-drain", REGISTRY, r'kAcquireEqualModes, 1,', 'kAcquireEqualModes, 0,'),
    ("aeq-note-missing", REGISTRY, r'"default since draw-path-plan\.md 32\.215, SL-3: an equal acquire is not drained for: a suspended one waits for the "\n     "latch of the landing write, a fresh one met by the published word and memory goes on"', '""'),
    # native_read_back (docs/draw-path-plan.md 32.182): the registry entry and the two pure sides of the read traps.
    ("nrb-default-fence", REGISTRY, r'kNativeReadBackModes, 1,', 'kNativeReadBackModes, 0,'),
    ("nrb-default-check", REGISTRY, r'kNativeReadBackModes, 1,', 'kNativeReadBackModes, 2,'),
    ("nrb-early-note-missing", REGISTRY, r'"default since draw-path-plan\.md 32\.215: GPU-written data is copied back when the guest reads an armed page, the GPU "\n     "writes over pages read before are copied back after their dispatch and at frame end \(native channels only\)"', '""'),
    ("nrb-projection-reads-neighbour", REGISTRY, r'static_cast<NativeReadBack>\(Sel\(resolution, "native_read_back"\)\.mode\)', 'static_cast<NativeReadBack>(Sel(resolution, "native_gpu_time").mode)'),
    ("nrb-check-classified-compat", REGISTRY, r'\{"trap-early-check", "experimental",', '{"trap-early-check", "compat",'),
    # 32.216 (D6): fence outside Vulkan, the selection on it.
    ("nrb-backend-ignored", REGISTRY, r'return vulkan \? selected : NativeReadBack::Fence;', 'return (vulkan || true) ? selected : NativeReadBack::Fence;'),
    ("nrb-backend-inverted", REGISTRY, r'return vulkan \? selected : NativeReadBack::Fence;', 'return !vulkan ? selected : NativeReadBack::Fence;'),
    # Every mode but fence takes the traps (32.182 and 32.186).
    ("nrb-traps-only-check", REGISTRY, r'NativeReadBackTraps\(NativeReadBack mode\) \{\n    return mode != NativeReadBack::Fence;', 'NativeReadBackTraps(NativeReadBack mode) {\n    return mode == NativeReadBack::TrapEarlyCheck;'),
    ("nrb-async-only-check", REGISTRY, r'NativeReadBackAsync\(NativeReadBack mode\) \{\n    return mode != NativeReadBack::Fence;', 'NativeReadBackAsync(NativeReadBack mode) {\n    return mode == NativeReadBack::TrapEarlyCheck;'),
    ("nrb-early-only-check", REGISTRY, r'NativeReadBackEarly\(NativeReadBack mode\) \{\n    return mode != NativeReadBack::Fence;', 'NativeReadBackEarly(NativeReadBack mode) {\n    return mode == NativeReadBack::TrapEarlyCheck;'),
    # 32.186 step 2: the read downloads in flight of trap-async.
    ("rdl-push-any-tick", RDL, r'entry\.tick < entries\.back\(\)\.tick', 'false'),
    ("rdl-rewrite-drops-landing", RDL, r'for \(Entry<Staging>& entry : entries\) \{\n            entry\.clean\.Subtract\(addr, size\);\n        \}', 'for (Entry<Staging>& entry : entries) {\n            entry.land.Subtract(addr, size);\n            entry.clean.Subtract(addr, size);\n        }'),
    ("rdl-replaced-still-lands", RDL, r'entry\.land\.Subtract\(addr, size\);\n            entry\.clean', 'entry.clean'),
    ("rdl-replaced-stays-clean", RDL, r'entry\.land\.Subtract\(addr, size\);\n            entry\.clean\.Subtract\(addr, size\);', 'entry.land.Subtract(addr, size);'),
    ("rdl-pop-past-tick", RDL, r'entries\.front\(\)\.tick <= tick', 'entries.front().tick <= tick + 1'),
    ("rdl-land-wrong-offset", RDL, r'copy\.offset \+ \(lower - copy\.addr\)', 'copy.offset'),
    # Anchored on the plain Land (its clean pass ends in `return written;`): LandGuarded and the retract in
    # LandGuardedChecked have the same lambda, and entry.clean.ForEachInRange (CleanIn) shares the prefix.
    ("rdl-land-ignores-clean", RDL, r'entry\.clean\.ForEach\(\[&\]\(DAddr lower, DAddr upper\) \{ clean\(lower, upper - lower\); \}\);\n    return written;', 'entry.land.ForEach([&](DAddr lower, DAddr upper) { clean(lower, upper - lower); });\n    return written;'),
    # critical-path-study 10.159 SB2-B2: the GPU writes over a fence copy in flight keep their mark when it lands.
    ("frw-landing-clears-all", FRW, r'if \(rewritten\.Empty\(\) \|\| !rewritten\.Intersects\(start, end - start\)\) \{', 'if (true) {'),
    ("frw-write-not-noted", FRW, r'if \(count > 0\) \{\n                rewritten\.Add', 'if (count > 0 && false) {\n                rewritten.Add'),
    ("frw-commit-keeps-rewrite", FRW, r'if \(size != 0 && !rewritten\.Empty\(\)\) \{\n            rewritten\.Subtract\(addr, size\);', 'if (false) {\n            rewritten.Subtract(addr, size);'),
    ("frw-landing-remembers", FRW, r'        rewritten\.Subtract\(start, end - start\);\n        return kept;', '        return kept;'),
    ("frw-add-ignored", FRW, r'if \(size != 0\) \{\n            rewritten\.Add\(addr, size\);', 'if (false) {\n            rewritten.Add(addr, size);'),
    # critical-path-study 10.152 SB2 (with 10.154 and SB2-B1 of 10.163): the download lots by packet position.
    ("dlt-add-skips-fold", DLT, r'outcome\.folded = FoldUpTo\(played, cache_of\);', 'outcome.folded = FoldUpTo(0, cache_of) + static_cast<std::uint32_t>(played * 0);'),
    ("dlt-collision-overwrites", DLT, r'if \(\(occupied & bit\) != 0 && slot\.number != number\) \{', 'if (false) {'),
    ("dlt-render-subtracts-pending", DLT, r'return seat\.in_order \? seat\.position : kEverything;', 'return seat.in_order ? kEverything : kEverything;'),
    ("dlt-back-spares-pending", DLT, r'return seat\.in_order \? seat\.position : kEverything;', 'return seat.in_order ? seat.position : 0;'),
    ("dlt-fold-before-done", DLT, r'return done \? playing : playing - 1;', 'return done ? playing : playing;'),
    ("dlt-add-direct-while-preparing", DLT, r'return mode == Mode::Positional && seat\.preparing != 0;', 'return mode == Mode::Positional && seat.preparing != 0 && false;'),
    ("dlt-fold-past-position", DLT, r'if \(slot\.number > position\) \{', 'if (slot.number > position + 1) {'),
    ("dlt-pending-after-takes-position", DLT, r'if \(slot\.number <= after\) \{', 'if (slot.number < after) {'),
    # docs/critical-path-study.md 10.178 FN2-D1: a posted fence asks only the lots up to its position.
    ("dlt-pending-up-to-ignores-position", DLT, r'if \(slot\.number <= position && !slot\.sets', 'if ((void)position, !slot.sets'),
    ("dlt-pending-up-to-stops-before-position", DLT, r'if \(slot\.number <= position && !slot\.sets', 'if (slot.number < position && !slot.sets'),
    # critical-path-study 10.152 SB3 (with 10.159 "SB3 e HT"): the submission in the packet and the recording tick.
    ("sip-recorded-through-cap", SIP, r'if \(record\.kind == TickKind::Stamped\) \{', 'if (true) {'),
    ("sip-stamped-on-device", SIP, r'        return Route::Cap;\n', '        return Route::Device;\n'),
    ("sip-open-not-submitted", SIP, r'return record\.tick == open_tick \? Route::SubmitThenDevice : Route::Device;', 'return Route::Device;'),
    ("sip-past-open-accepted", SIP, r'if \(record\.tick > open_tick\) \{', 'if (false) {'),
    ("sip-zero-waits", SIP, r'if \(record\.tick == 0\) \{', 'if (false) {'),
    ("sip-submit-after-wait", SIP, r'        submit\(reason\);\n        wait_device\(record\.tick\);', '        wait_device(record.tick);\n        submit(reason);'),
    ("sip-counter-ignores-packet", SIP, r'return mode == Mode::On && playing_packet != 0;', 'return (static_cast<void>(playing_packet), mode == Mode::On);'),
    ("sip-counter-ignores-mode", SIP, r'return mode == Mode::On && playing_packet != 0;', 'return (static_cast<void>(mode), playing_packet != 0);'),
    # 32.186 step 2: trap-async has its name and its class.
    # The names are aligned by clang-format: the spaces before the '?' vary.
    ("rtb-active-every-channel", RTB, r'return policy_trap && !async_buffer_downloads;', 'return policy_trap && (async_buffer_downloads || true);'),
    ("rtb-arm-never-recorded", RTB, r'if \(armed != 0\) \{\n            ranges\.Add', 'if (false) {\n            ranges.Add'),
    ("rtb-arm-whole-range", RTB, r'if \(lower > next\) \{', 'if (false) {'),
    ("rtb-forget-nothing", RTB, r'ranges\.Subtract\(begin, end - begin\);', '(void)begin;\n        (void)end;'),
    ("rtb-area-ignores-texture", RTB, r'if \(texture\) \{\n        area = \*texture;', 'if (false) {\n        area = *texture;'),
    ("rtb-area-no-buffer-flush", RTB, r'area\.preemtive = false;', 'area.preemtive = true;'),
    # docs/critical-path-study.md 10.164 (guest_read_protection=verify): what the area found, on the read's pages or beside.
    ("rtb-found-dropped", RTB, r'area\.found = FoundOnReadPages\(address, size, area, buffer_gpu_modified\);', '(void)0;'),
    ("rtb-found-beside-as-own", RTB, r'\? VideoCore::FlushFound::Buffer : VideoCore::FlushFound::BufferBeside;', '? VideoCore::FlushFound::Buffer : VideoCore::FlushFound::Buffer;'),
    ("rtb-found-asks-always", RTB, r'if \(area\.start_address == begin && area\.end_address == end\) \{', 'if (false && area.start_address == begin && area.end_address == end) {'),
    ("rtb-area-unaligned", RTB, r'\.start_address = Common::AlignDown\(address, PAGE_SIZE\),', '.start_address = address,'),
    ("rtc-selective-with-reactive", RTC, r'return active && !reactive_flushing && fastmem && !nce;', 'return active && (reactive_flushing || true) && fastmem && !nce;'),
    ("rtc-selective-under-nce", RTC, r'return active && !reactive_flushing && fastmem && !nce;', 'return active && !reactive_flushing && fastmem && (nce || true);'),
    ("rtc-asks-always", RTC, r'return !selective \|\| armed;', 'return selective || !selective || armed;'),
    ("rtc-arm-uncached", RTC, r'if \(!is_cached\(page\) \|\| !SetBit\(page\)\)', 'if (!(is_cached(page) || true) || !SetBit(page))'),
    ("rtc-disarm-keeps-protection", RTC, r'ClearBit\(page\);\n            unprotect\(page\);', 'ClearBit(page);\n            (void)unprotect;'),
    ("rtc-disarm-stale-count", RTC, r'count\.fetch_sub\(disarmed, std::memory_order_relaxed\);', '(void)disarmed;'),
    ("rtc-reprotect-nothing", RTC, r'protect\(page\);\n            \+\+protected_pages;', '(void)protect;\n            (void)page;\n            ++protected_pages;'),
    # docs/critical-path-study.md 10.164 and 10.168 GR-B2 (GR1): the order of the arm, the disarm and the recache.
    ("rtc-protect-before-bit", RTC, r'if \(!is_cached\(page\) \|\| !SetBit\(page\)\) \{', 'if (protects && is_cached(page) && !Armed(page, page + 1)) {\n                protect(page, 1);\n            }\n            if (!is_cached(page) || !SetBit(page)) {'),
    ("rtc-generation-only-after-protect", RTC, r'generation\.fetch_add\(1, std::memory_order_release\);\n        bump\(\);', 'generation.fetch_add(1, std::memory_order_release);'),
    ("rtc-no-bump-after-protect", RTC, r'if \(protects\) \{\n                bump\(\);', 'if (false) {\n                bump();'),
    ("rtc-unprotect-with-bit-set", RTC, r'ClearBit\(page\);\n            unprotect\(page\);', 'unprotect(page);\n            ClearBit(page);'),
    ("rtc-recache-without-reprotect", RTC, r'return traps && cached && gives_permission;', 'return false && traps && cached && gives_permission;'),
    ("rtc-map-generation-still", RTC, r'ArmResult result\{\};\n        generation\.fetch_add\(1, std::memory_order_release\);', 'ArmResult result{};'),
    ("rtc-area-ignores-generation", RTC, r'if \(generation\.load\(std::memory_order_relaxed\) != generation_seen\)', 'if (false && generation_seen != 0)'),
    ("rtc-clear-nothing", RTC, r'ClearBit\(page\);\n            \+\+cleared;', '(void)page;\n            ++cleared;'),
    ("rtc-armed-ignores-low-edge", RTC, r'& ~\(\(u64\{1\} << low\) - 1\);', '& ~(u64{0} * low);'),
    # 10.168 GR-B3 (a): the one decision of the five read sites.
    ("rtc-site-owner-asks-always", RTC, r'if \(mode == Protection::Owner\) \{\n        return armed\(\);', 'if (mode == Protection::Owner) {\n        return true;'),
    ("rtc-site-block-reads-map", RTC, r'if \(site != ReadSite::Value \|\| !selective\) \{', 'if (!selective || (site != ReadSite::Value && false)) {'),
    ("rtc-site-map-without-selective", RTC, r'if \(site != ReadSite::Value \|\| !selective\) \{', 'if (site != ReadSite::Value) {'),
    # 10.178 GR-B6: the area of a read is a device range; the map is disarmed by the guest pages behind it.
    ("rtc-runs-device-pages", RTC, r'release\(\);\n            run_process = process;\n            run_begin = guest_page;', 'release();\n            run_process = process;\n            run_begin = page;'),
    ("rtc-runs-join-gaps", RTC, r' \|\| guest_page != run_begin \+ run_pages\) \{', ') {'),
    ("rtc-runs-keep-unbacked", RTC, r'if \(guest_page == 0\) \{\n            release\(\);\n            continue;\n        \}', ''),
    # 10.164, 10.168 GR-B3 (b), GR-B5, 10.231, 10.234 GR2-B2: the mode in effect and the verdict of verify.
    ("rtc-non-vulkan-allows-owner", RTC, r'if \(!vulkan\) \{\n        return \{Protection::Blanket, ProtectionFallback::NonVulkanBackend\};\n    \}', '(void)vulkan;'),
    ("rtc-verify-without-traps", RTC, r'if \(!read_traps\) \{\n        return \{Protection::Blanket, ProtectionFallback::NoReadTraps\};\n    \}', '(void)read_traps;'),
    ("rtc-verify-without-reactive", RTC, r'if \(!reactive_flushing\) \{\n        return \{Protection::Blanket, ProtectionFallback::ReactiveFlushingOff\};\n    \}', '(void)reactive_flushing;'),
    ("rtc-owner-under-nce", RTC, r'if \(requested == Protection::Owner && nce\) \{\n        return \{Protection::Blanket, ProtectionFallback::Nce\};\n    \}', '(void)nce;'),
    ("rtc-owner-without-fastmem", RTC, r'if \(requested == Protection::Owner && !fastmem\) \{\n        return \{Protection::Blanket, ProtectionFallback::NoFastmem\};\n    \}', '(void)fastmem;'),
    ("rtc-owner-stays-blanket", RTC, r'return \{requested, ProtectionFallback::None\};', 'return {requested == Protection::Owner ? Protection::Blanket : requested, ProtectionFallback::None};'),
    ("rtc-selective-for-owner-off", RTC, r'if \(mode == Protection::Owner\) \{\n        return active && fastmem && !nce;\n    \}', 'if (mode == Protection::Owner) {\n        return false;\n    }'),
    ("rtc-selective-for-owner-under-nce", RTC, r'return active && fastmem && !nce;', 'return active && fastmem;'),
    ("rtc-selective-for-owner-no-fastmem", RTC, r'return active && fastmem && !nce;', 'return active && !nce;'),
    ("rtc-verdict-ignores-armed", RTC, r'return armed_before \? Verdict::Agree : Verdict::Disagree;', 'return armed_before ? Verdict::Agree : Verdict::Agree;'),
    ("rtc-verdict-beside-disagrees", RTC, r'return found_beside \? Verdict::Beside : Verdict::NotFound;', 'return found_beside ? (armed_before ? Verdict::Agree : Verdict::Disagree) : Verdict::NotFound;'),
    ("rtc-arm-past-uncounted", RTC, r'result\.outside = end - \(first > pages \? first : pages\);', 'result.outside = 0;'),
    # 32.188: the early downloads (trap-early, trap-early-check): the helpers, the fresh bytes, the newest entry, the bound.
    ("rdl-fresh-is-landing", RDL, r'entry\.clean\.ForEachInRange\(addr, size, fresh\);', 'entry.land.ForEachInRange(addr, size, fresh);'),
    ("rdl-fresh-whole-entry", RDL, r'entry\.clean\.ForEachInRange\(addr, size, fresh\);', 'entry.clean.ForEachInRange(addr, size + 0x40, fresh);'),
    ("rdl-newest-is-oldest", RDL, r'if \(entry\.land\.Intersects\(addr, size\)\) \{\n                newest = Newest\{entry\.tick, entry\.early\};', 'if (entry.land.Intersects(addr, size) && newest.tick == 0) {\n                newest = Newest{entry.tick, entry.early};'),
    ("rdl-newest-by-clean", RDL, r'if \(entry\.land\.Intersects\(addr, size\)\) \{', 'if (entry.clean.Intersects(addr, size)) {'),
    ("rdl-budget-no-entry-bound", RDL, r'entries_in_flight < kMaxEntries && ', 'entries_in_flight <= kMaxEntries && '),
    ("rdl-budget-ignores-frame", RDL, r'bytes <= kBytesPerFrame - frame_bytes', 'bytes <= kBytesPerFrame'),
    ("rdl-budget-not-reset", RDL, r'void NewFrame\(\) \{\n        frame_bytes = 0;', 'void NewFrame() {\n        frame_bytes = frame_bytes;'),
    # D1 (critical-path-study.md 10.42): the landing over CPU writes still held.
    ("rdl-d1-early-ignores-held", RDL, r'if \(entry\.early && !merged\.empty\(\)\) \{', 'if (false) {'),
    ("rdl-d1-early-lands-anyway", RDL, r'result\.dropped = true;\n            result\.written = 0;\n            return result;', 'result.dropped = true;'),
    ("rdl-d1-held-written", RDL, r'if \(!is_held\) \{\n                    write\(', 'if (true) {\n                    write('),
    ("rdl-d1-drop-bytes-zero", RDL, r'\{\n\s+result\.dropped_bytes \+= upper - lower;', '{\n                result.dropped_bytes += 0;'),
    ("rdl-d1-held-offset", RDL, r'write\(piece_lower, copy\.offset \+ \(piece_lower - copy\.addr\), ', 'write(piece_lower, copy.offset, '),
    ("rdl-d1-held-skips-clean", RDL, r'entry\.clean\.ForEach\(\[&\]\(DAddr lower, DAddr upper\) \{ clean\(lower, upper - lower\); \}\);\n    return result;', '(void)clean;\n    return result;'),
    ("rdl-d1-merge-unsorted", RDL, r'std::sort\(ranges\.begin\(\), ranges\.end\(\), [^\n]*\n', ''),
    ("rdl-d1-merge-not-touching", RDL, r'range\.lower <= ranges\[out - 1\]\.upper', 'range.lower < ranges[out - 1].upper'),
    ("rdl-d1-merge-shrinks", RDL, r'ranges\[out - 1\]\.upper = \(std::max\)\(ranges\[out - 1\]\.upper, range\.upper\);', 'ranges[out - 1].upper = range.upper;'),
    ("rdl-d1-early-always-dropped", RDL, r'if \(result\.over_held != 0\) \{\n            result\.dropped = true;', 'if (true) {\n            result.dropped = true;'),
    # D1-B1 (critical-path-study.md 10.47, 10.50): the writes a Gather took and the caches did not apply, and the check after the landing.
    ("rdl-d1-pending-ignored", RDL, r'if \(!pending_apply\) \{\n        return LandGuarded', 'if ((void)pending_apply, true) {\n        return LandGuarded'),
    ("rdl-d1-pending-not-dropped", RDL, r'result\.dropped = true;\n        result\.dropped_pending_apply = true;\n        return result;', 'result.dropped_pending_apply = true;\n        return result;'),
    ("rdl-d1-pending-read-dropped", RDL, r'    if \(entry\.early\) \{\n        for \(const Copy& copy', '    if (true) {\n        for (const Copy& copy'),
    ("rdl-d1-pending-bytes-zero", RDL, r'\{ result\.dropped_bytes \+= upper - lower; \}', '{ result.dropped_bytes += 0 * (upper - lower); }'),
    ("rdl-d1-pending-flag-missing", RDL, r'result\.landed_pending_apply = true;', ''),
    ("rdl-d1-pending-counter-swapped", RDL, r'result\.dropped = true;\n        result\.dropped_pending_apply = true;', 'result.dropped = true;\n        result.landed_pending_apply = true;'),
    ("rdl-d1-gather-epoch-ignored", RDL, r'epoch_after != epoch_before \|\| ', 'static_cast<bool>(epoch_before * 0 + epoch_after * 0) || '),
    ("rdl-d1-gather-pending-ignored", RDL, r' \|\| pending_after_write != 0', ' || pending_after_write * 0 != 0'),
    ("rdl-d1-gather-double-count", RDL, r'check\.gather_during = !pending_at_landing && ', 'check.gather_during = (pending_at_landing || true) && '),
    ("rdl-d1-raced-ignored", RDL, r'check\.raced = true;', ''),
    ("rdl-d1-raced-bytes-zero", RDL, r'check\.raced_bytes \+= upper - lower;', 'check.raced_bytes += 0 * (upper - lower);'),
    ("rdl-d1-raced-counter-swapped", RDL, r'check\.raced = true;', 'check.gather_during = true;'),
    ("rdl-d1-held-after-unused", RDL, r'const std::vector<HeldRange> merged = MergeHeld\(held_after\);', '(void)held_after;\n    const std::vector<HeldRange> merged = MergeHeld(std::vector<std::pair<DAddr, u64>>{});'),
    ("rdl-d1-retract-skipped", RDL, r'if \(out\.check\.Any\(\) && entry\.early\) \{', 'if (false) {'),
    ("rdl-d1-retract-raced-only", RDL, r'if \(out\.check\.Any\(\) && entry\.early\) \{', 'if (out.check.raced && entry.early) {'),
    ("rdl-d1-retract-non-early", RDL, r'if \(out\.check\.Any\(\) && entry\.early\) \{', 'if (out.check.Any()) {'),
    ("rdl-d1-check-after-nothing-written", RDL, r'if \(out\.landing\.dropped \|\| out\.landing\.written == 0\) \{', 'if (out.landing.dropped) {'),
    ("rdl-d1-check-never", RDL, r'if \(out\.landing\.dropped \|\| out\.landing\.written == 0\) \{', 'if (true) {'),
    ("rdl-d1-written-not-recorded", RDL, r'written\.emplace_back\(addr, length\);', ''),
    # critical-path-study.md 10.163 item 2 (LR1, read_landing=batch): the photo before taken after the first entry wrote; one
    # photo for both checks; an early entry not dropped in a batch another entry marked.
    ("rdl-lr1-photo-after-first-write", RDL, r'const auto before = photo\(\);',
     '(void)Land(\n        entries.front(), [&](DAddr a, u64 o, u64 l) { write(std::size_t{0}, a, o, l); },\n'
     '        [&](DAddr a, u64 l) { clean(std::size_t{0}, a, l); });\n    const auto before = photo();'),
    ("rdl-lr1-one-photo", RDL, r'const auto second = observe\(\);', 'const auto& second = ((void)observe, before);'),
    ("rdl-lr1-early-kept-in-marked-batch", RDL, r'if \(entry\.early && out\.marked_before\) \{',
     'if (entry.early && (out.pending_apply || own[index].over_held != 0)) {'),
    # D1/LR1: reader-claimed early download bytes land skipping held+published applying writes, and drop whole on unlisted mid-Gather (10.222/10.223).
    ("rdl-d1-claim-not-recorded", RDL, r'if \(entry\.early\) \{\n                    entry\.required\.Add\(lower, upper - lower\);\n                \}',
     'if (false && entry.early) {\n                    entry.required.Add(lower, upper - lower);\n                }'),
    ("rdl-d1-batch-drops-claimed-early", RDL, r'if \(!out\.pending_apply && !entry\.required\.Empty\(\)\) \{\n                landing = LandRequiredMerged\(',
     'if (false && !out.pending_apply && !entry.required.Empty()) {\n                landing = LandRequiredMerged('),
    ("rdl-d1-unlisted-pending-lands-claimed-early", RDL, r'    if \(entry\.early\) \{\n        for \(const Copy& copy : entry\.copies\)',
     '    if (entry.early && !entry.required.Empty()) {\n        return LandRequiredMerged(entry, MergeHeld(held), true, std::forward<Write>(write), std::forward<Clean>(clean));\n    }\n    if (entry.early) {\n        for (const Copy& copy : entry.copies)'),
    ("rdl-d1-batch-unlisted-pending-lands-claimed-early", RDL, r'if \(!out\.pending_apply && !entry\.required\.Empty\(\)\) \{\n                landing = LandRequiredMerged\(\n                    entry, merged, false,',
     'if (!entry.required.Empty()) {\n                landing = LandRequiredMerged(\n                    entry, merged, out.pending_apply,'),
    ("rdl-d1-dropped-required-not-set", RDL, r'result\.dropped_required = !entry\.required\.Empty\(\);',
     'result.dropped_required = false;'),
    ("rdl-d1-batch-dropped-required-not-set", RDL, r'landing\.dropped_required = !entry\.required\.Empty\(\);',
     'landing.dropped_required = false;'),
    ("rdl-d1-held-drops-claimed-early", RDL, r'if \(result\.over_held != 0 && !entry\.required\.Empty\(\)\) \{',
     'if (false && result.over_held != 0 && !entry.required.Empty()) {'),
    ("rdl-d1-required-ignores-held", RDL, r'if \(is_held\) \{\n                        result\.first_over_held =',
     'if (false && is_held) {\n                        result.first_over_held ='),
    ("rdl-d1-required-lands-whole-entry", RDL, r'total_land \+= upper - lower;\n            entry\.required\.ForEachInRange\(lower, upper - lower, \[&\]\(DAddr req_lower, DAddr req_upper\) \{',
     'total_land += upper - lower;\n            [&](DAddr a, u64 s, auto&& fn) { fn(a, a + s); }(lower, upper - lower, [&](DAddr req_lower, DAddr req_upper) {'),
    # D1-B1 permanent fix (critical-path-study.md 10.224): LandingWriteGate serialization.
    ("lwg-writer-ignores-active-landing", LWG, r'if \(active_landings_\.load\(std::memory_order_seq_cst\) == 0\) \[\[likely\]\] \{\n                return;\n            \}',
     'if (true) [[likely]] {\n                return;\n            }'),
    ("lwg-landing-skips-drain", LWG, r'while \(slots_\[i\]\.depth\.load\(std::memory_order_seq_cst\) != 0\) \{',
     'while (false && slots_[i].depth.load(std::memory_order_seq_cst) != 0) {'),
    ("lwg-dedicated-no-depth-store", LWG, r'if \(thread_slot < kDedicatedSlots\) \{\n            slots_\[thread_slot\]\.depth\.store\(1, std::memory_order_seq_cst\);',
     'if (thread_slot < kDedicatedSlots) {\n            (void)thread_slot;'),
    # GR1/GR2 gate (read_trap_pages.h & rasterizer_download_area.h): disarm guards, clear count, process run boundaries.
    ("gr1-confirm-disarm-ignores-buffer-only", RDA, r'clean_for_disarm = buffer_only && clean;', 'clean_for_disarm = clean;'),
    ("gr1-confirm-disarm-ignores-clean", RDA, r'clean_for_disarm = buffer_only && clean;', '(void)clean;\n        clean_for_disarm = buffer_only;'),
    ("gr2-clear-area-ignores-textures-checked", RDA, r'\(textures_checked && !textures_clean\)', '(!textures_clean)'),
    ("gr2-clear-area-ignores-textures-dirty", RDA, r'\(textures_checked && !textures_clean\)', 'false'),
    ("gr2-clear-area-ignores-read-traps", RDA, r'return read_traps && \(!buffers_clean', '(void)read_traps;\n        return (!buffers_clean'),
    ("rtc-clear-stale-count", RTC, r'count\.fetch_sub\(cleared, std::memory_order_relaxed\);', '(void)cleared;'),
    ("rtc-runs-join-processes", RTC, r'process != run_process \|\| ', ''),
    ("rtc-unarmed-runs-includes-armed", RTC, r'if \(Armed\(page, page \+ 1\)\) \{\n                flush\(\);\n                continue;\n            \}',
     'if (false && Armed(page, page + 1)) {\n                flush();\n                continue;\n            }'),
    # inline_upload_defer: caches by default, EDEN_INLINE_DEFER=0|1|2 alias.
    ("iud-default-immediate", REGISTRY, r'kInlineUploadDeferModes,\n     1,', 'kInlineUploadDeferModes,\n     0,'),
    ("iud-default-all", REGISTRY, r'kInlineUploadDeferModes,\n     1,', 'kInlineUploadDeferModes,\n     2,'),
    ("iud-caches-classified-compat", REGISTRY, r'\{"caches", "experimental",\n     "new default: non-quiet fallback inline uploads', '{"caches", "compat",\n     "new default: non-quiet fallback inline uploads'),
    ("iud-caches-note-missing", REGISTRY, r'"new default: non-quiet fallback inline uploads not uploaded in-place defer buffer and shader cache invalidations "\n     "to FlushCaching; A/B against immediate owed before main"', '""'),
    ("iud-all-classified-compat", REGISTRY, r'\{"all", "experimental", "mitigation: also defers texture cache invalidation to FlushCaching"\}', '{"all", "compat", "mitigation: also defers texture cache invalidation to FlushCaching"}'),
    ("iud-projection-reads-neighbour", REGISTRY, r'static_cast<InlineUploadDefer>\(Sel\(resolution, "inline_upload_defer"\)\.mode\)', 'static_cast<InlineUploadDefer>(Sel(resolution, "query_copy_wait").mode)'),
    ("iud-enum-order-swapped", REGISTRY, r'enum class InlineUploadDefer : std::uint8_t \{ Immediate = 0, Caches = 1, All = 2 \};', 'enum class InlineUploadDefer : std::uint8_t { Immediate = 0, All = 1, Caches = 2 };'),
    ("iud-alias-accepts-three", REGISTRY, r'if \(value == "2"\) \{\n        return 2;\n    \}', 'if (value == "2") {\n        return 2;\n    }\n    if (value == "3") {\n        return 2;\n    }'),
    ("iud-alias-ignores-zero", REGISTRY, r'if \(value == "0"\) \{\n        return 0;\n    \}', 'if (false && value == "0") {\n        return 0;\n    }'),
    ("iud-alias-returns-wrong-mode", REGISTRY, r'if \(value == "1"\) \{\n        return 1;\n    \}', 'if (value == "1") {\n        return 2;\n    }'),
    # feedback_barrier: written by default, no alias; the registry entry and the pure decisions.
    ("fbb-default-always", REGISTRY, r'kFeedbackBarrierModes, 1,', 'kFeedbackBarrierModes, 0,'),
    ("fbb-written-classified-compat", REGISTRY, r'\{"written", "experimental",(?=\s+"new default: a draw sampling the bound depth)', '{"written", "compat",'),
    ("fbb-projection-reads-neighbour", REGISTRY, r'static_cast<FeedbackBarrier>\(Sel\(resolution, "feedback_barrier"\)\.mode\)', 'static_cast<FeedbackBarrier>(Sel(resolution, "inline_upload_defer").mode)'),
    ("fbb-depth-write-without-test", FBB, r'return \(depth_test && depth_write\) \|\| stencil_test;', 'return depth_write || stencil_test;'),
    ("fbb-stencil-not-a-write", FBB, r'return \(depth_test && depth_write\) \|\| stencil_test;', 'return (depth_test && depth_write);'),
    ("fbb-clean-ignores-clear", FBB, r'return !begins_with_clear && !next_draw_writes;', 'return !next_draw_writes;'),
    ("fbb-clean-ignores-first-draw", FBB, r'return !begins_with_clear && !next_draw_writes;', 'return !begins_with_clear;'),
    ("fbb-ignores-pending-clear", FBB, r'return !clear_pending && \(!pass_open \|\| pass_clean\);', 'return (!pass_open || pass_clean);'),
    ("fbb-open-pass-always-clean", FBB, r'return !clear_pending && \(!pass_open \|\| pass_clean\);', 'return !clear_pending;'),
    ("fbb-written-never-ends", FBB, r'return mode == Mode::Always \|\| !reads_loaded_depth;', 'return mode == Mode::Always;'),
    ("fbb-written-always-ends", FBB, r'return mode == Mode::Always \|\| !reads_loaded_depth;', 'return true;'),
    # color_feedback: written by default, no alias; the registry entry and the pure decisions.
    ("cfb-default-guest", REGISTRY, r'kColorFeedbackModes, 1,', 'kColorFeedbackModes, 0,'),
    ("cfb-written-classified-compat", REGISTRY, r'\{"written", "experimental",(?=\s+"new default: a draw sampling one of its colour)', '{"written", "compat",'),
    ("cfb-projection-reads-neighbour", REGISTRY, r'static_cast<ColorFeedback>\(Sel\(resolution, "color_feedback"\)\.mode\)', 'static_cast<ColorFeedback>(Sel(resolution, "feedback_barrier").mode)'),
    ("cfb-ignores-pending-clear", FBB, r'return !clear_pending && !pass_open;', 'return (void)clear_pending, !pass_open;'),
    ("cfb-open-pass-reads-loaded", FBB, r'return !clear_pending && !pass_open;', 'return (void)pass_open, !clear_pending;'),
    ("cfb-written-never-ends", FBB, r'return mode == ColorMode::Written && !reads_loaded_color;', 'return (void)mode, (void)reads_loaded_color, false;'),
    ("cfb-written-always-ends", FBB, r'return mode == ColorMode::Written && !reads_loaded_color;', 'return (void)reads_loaded_color, mode == ColorMode::Written;'),
    ("cfb-guest-ends", FBB, r'return mode == ColorMode::Written && !reads_loaded_color;', 'return (void)mode, !reads_loaded_color;'),
    ("iud-alias-hint-wrong", REGISTRY, r'"EDEN_INLINE_DEFER",\n     InlineUploadDeferAlias,\n     "0, 1 or 2",', '"EDEN_INLINE_DEFER",\n     InlineUploadDeferAlias,\n     "4 or 64",'),
]

# Source-contract mutations for files that no harness compiles directly: the baseline binary runs against a mutated
# copy passed through the corresponding environment variable (same pattern as query-publication-harness/mutants.py).
SOURCE_MUTATIONS = [
    ("gr2-track-image-skips-rearm", "VIBEDEN_TEXTURE_CACHE_SOURCE", TC_SRC,
     r'    if \(image_read_traps && True\(image\.flags & ImageFlagBits::GpuModified\)\) \[\[unlikely\]\] \{\n'
     r'(?:[ \t]*//[^\n]*\n)*'
     r'[ \t]*ArmImageReadTraps\(image_id, image\);\n'
     r'    \}',
     '    // mutant: TrackImage skips re-arming GPU-modified image'),
    ("gr2-track-image-early-return", "VIBEDEN_TEXTURE_CACHE_SOURCE", TC_SRC,
     r'device_memory\.UpdatePagesCachedCount\(image\.cpu_addr, image\.guest_size_bytes, 1\);\n        \}',
     'device_memory.UpdatePagesCachedCount(image.cpu_addr, image.guest_size_bytes, 1);\n        }\n        return;'),
    ("gr2-get-flush-area-skips-has-image", "VIBEDEN_VK_RASTERIZER_SOURCE", VKR_SRC,
     r'buffer_only = page_end > page_begin && !texture_cache\.HasImageInRegion\(page_begin, page_end - page_begin\);',
     'buffer_only = page_end > page_begin;'),
    ("gr2-tc-get-flush-area-anticipates-forced", "VIBEDEN_TEXTURE_CACHE_SOURCE", TC_SRC,
     r'if \(IsDownloadable\(image\)\) \{\n                area->preemtive = false;\n            \}',
     'area->preemtive &= image.info.forced_flushed;\n            image.info.forced_flushed = true;'),
    ("gr2-tc-download-clears-gpu-modified-early", "VIBEDEN_TEXTURE_CACHE_SOURCE", TC_SRC,
     r'images\.push_back\(image_id\);\n    \}\);\n    if \(images\.empty\(\)\) \{',
     'image.flags &= ~ImageFlagBits::GpuModified;\n        images.push_back(image_id);\n    });\n    if (images.empty()) {'),
    ("gr2-tc-download-marks-forced-unconditional", "VIBEDEN_TEXTURE_CACHE_SOURCE", TC_SRC,
     r'if \(image_read_traps && from_cpu_read\) \{\n            image\.info\.forced_flushed = true;\n        \}',
     'image.info.forced_flushed = true;'),
    ("gr2-tc-image-read-traps-ignores-owner", "VIBEDEN_TEXTURE_CACHE_SOURCE", TC_SRC,
     r'return effective\.mode == RT::Protection::Verify \|\| effective\.mode == RT::Protection::Owner;',
     'return effective.mode == RT::Protection::Verify;'),
    ("gr2-vkr-flush-for-read-omits-from-cpu-read", "VIBEDEN_VK_RASTERIZER_SOURCE", VKR_SRC,
     r'texture_cache\.DownloadMemory\(addr, size, track_guest_read_protection\);',
     'texture_cache.DownloadMemory(addr, size);'),
    ("gr2-vkr-flush-for-read-omits-textures-checked", "VIBEDEN_VK_RASTERIZER_SOURCE", VKR_SRC,
     r'status\.textures_checked = track_guest_read_protection;',
     'status.textures_checked = false;'),
    ("gr2-gpu-on-cpu-read-omits-textures-checked", "VIBEDEN_GPU_SOURCE", GPU_SRC,
     r'if \(read_status\.ShouldClearCachedArea\(read_traps\)\)',
     'if (read_traps && !read_status.buffers_clean)'),
    ("gr2-mem-uncache-protects-before-clear", "VIBEDEN_MEMORY_SOURCE", MEM_SRC,
     r'ClearReadTrapPages\(first_page, first_page \+ num_pages\);\n            if \(current_page_table->fastmem_arena\) \{\n                host_buffer->Protect\(vaddr, size,\n                                     Common::MemoryPermission::Read \| Common::MemoryPermission::Write\);\n            \}',
     'if (current_page_table->fastmem_arena) {\n                host_buffer->Protect(vaddr, size,\n                                     Common::MemoryPermission::Read | Common::MemoryPermission::Write);\n            }\n            ClearReadTrapPages(first_page, first_page + num_pages);'),
    ("gr2-mem-handle-download-pre-disarms-owner", "VIBEDEN_MEMORY_SOURCE", MEM_SRC,
     r'if \(!tracked\.track\) \{\n                DisarmReadTraps\(masked_vaddr, size\);\n            \}',
     'DisarmReadTraps(masked_vaddr, size);'),
    ("gr2-mem-handle-download-skips-joint-disarm", "VIBEDEN_MEMORY_SOURCE", MEM_SRC,
     r'all_clean_for_disarm &= area\.clean_for_disarm;',
     'all_clean_for_disarm |= area.clean_for_disarm;', 2),
    ("gr2-mem-arm-image-rejects-owner", "VIBEDEN_MEMORY_SOURCE", MEM_SRC,
     r'if \(guest_read_protection != ReadTraps::Protection::Verify &&\n            guest_read_protection != ReadTraps::Protection::Owner\)',
     'if (guest_read_protection != ReadTraps::Protection::Verify)'),
    ("gr2-mem-recache-grants-read-before-trap", "VIBEDEN_MEMORY_SOURCE", MEM_SRC,
     r'if \(ReadTraps::ReprotectAfterCache\(read_traps_policy, true, perm != Common::MemoryPermission\{\}\)\)\n                \[\[unlikely\]\] \{\n                ProtectCachedRegionWithTraps\(vaddr, size, perm\);\n            \} else \{\n                host_buffer->Protect\(vaddr, size, perm\);\n            \}',
     'host_buffer->Protect(vaddr, size, perm);\n            if (ReadTraps::ReprotectAfterCache(read_traps_policy, true, perm != Common::MemoryPermission{}))\n                [[unlikely]] {\n                ProtectCachedRegionWithTraps(vaddr, size, perm);\n            }'),
]


SOURCES = [
    "src/tests/common/policy.cpp",
    "src/tests/common/policy_session_peer.cpp",
    "src/tests/video_core/compute_write_order.cpp",
    "src/tests/video_core/native_acquire_fences.cpp",
    "src/tests/video_core/pipeline_cache_owner.cpp",
    "src/tests/video_core/held_write_answer.cpp",
    "src/tests/video_core/diag_skip.cpp",
    "src/tests/video_core/diag_ceiling.cpp",
    "src/tests/video_core/feedback_barrier.cpp",
    "src/tests/video_core/gpu_thread_placement.cpp",
    "src/tests/video_core/read_traps.cpp",
    "src/tests/core/read_trap_pages.cpp",
    "src/tests/video_core/read_downloads.cpp",
    "src/tests/video_core/fence_rewrites.cpp",
    "src/tests/video_core/download_lots.cpp",
    "src/tests/video_core/submit_in_packet.cpp",
]


def obj_stem(src):
    path = Path(src)
    return f"{path.parent.name}-{path.stem}"


def dep_paths(dep_file):
    text = dep_file.read_text().replace("\\\n", " ")
    deps = set()
    for line in text.splitlines():
        if ":" not in line:
            continue
        _, rhs = line.split(":", 1)
        for token in rhs.split():
            deps.add(Path(token).resolve())
    return deps


def compile_binary(directory, baseline_objs=None, mutated_header=None):
    binary = directory / "ph"
    binary.unlink(missing_ok=True)
    cxx = os.environ.get("CXX", "g++")
    flags = ["-std=c++20", "-Wall", "-Wextra", "-Werror", "-pthread", "-O1",
             "-I", str(directory), "-I", str(ROOT / "tools/list-diag-harness/stub"), "-I", str(ROOT / "src")]
    if baseline_objs is not None and mutated_header is not None:
        mutated_path = (ROOT / "src" / mutated_header).resolve()
        to_compile = [src for src in SOURCES if mutated_path in baseline_objs[src][1]]
        if not to_compile:
            to_compile = list(SOURCES)
    else:
        to_compile = list(SOURCES)

    def build_one(src):
        stem = obj_stem(src)
        obj = directory / f"{stem}.o"
        dep = directory / f"{stem}.d"
        cmd = [cxx, *flags, "-MMD", "-MP", "-MF", str(dep), "-c", str(ROOT / src), "-o", str(obj)]
        proc = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        return src, cmd, proc

    jobs = max(1, int(os.environ.get("POLICY_JOBS", os.cpu_count() or 2)))
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=min(jobs, len(to_compile))) as pool:
        for res in pool.map(build_one, to_compile):
            results.append(res)

    compiled = set(to_compile)
    with (directory / "build.log").open("w") as log:
        for _, cmd, proc in results:
            if proc.stdout:
                log.write(proc.stdout)
            if proc.returncode != 0:
                raise subprocess.CalledProcessError(proc.returncode, cmd, output=proc.stdout)
        objs = [directory / f"{obj_stem(src)}.o" if src in compiled else baseline_objs[src][0] for src in SOURCES]
        link_cmd = [cxx, "-std=c++20", "-pthread", "-O1", *(str(o) for o in objs),
                    "-lCatch2Main", "-lCatch2", "-o", str(binary)]
        subprocess.run(link_cmd, check=True, stdout=log, stderr=subprocess.STDOUT)
    return binary


def targets(binary):
    listing = subprocess.run([str(binary), "[policy-pure]", "--list-tests", "--verbosity", "quiet"],
                             check=True, text=True, stdout=subprocess.PIPE).stdout.strip().splitlines()
    if not listing or any(not name.startswith(("policy", "compute write order", "GR1-F1", "GR2")) for name in listing):
        raise RuntimeError("invalid pure test listing")
    result = [(name, name.replace(",", r"\,"), {}) for name in listing]
    result += [
        ("real Policy grain64 + contained keep", "[policy-e2e]", {
            "EDEN_POLICY": "held_write_grain=legacy-64,contained_images=keep",
            "POLICY_EXPECT_GRAIN": "64", "POLICY_EXPECT_ORIGIN": "3", "POLICY_EXPECT_ERRORS": "0"}),
        ("shared capture / D2 / two TUs", "[policy-capture]", {"EDEN_DIRTY_GRAIN": "64"}),
    ]
    return result


def run_case(binary, spec, env, log):
    return run_case_with(binary, spec, env, log, EXIT_PROTOCOL)


def exercise(binary, directory, extra_env=None):
    failed = []
    cases = targets(binary)
    for index, (name, spec, inputs) in enumerate(cases):
        env = clean_env()
        env.pop("VIBEDEN_TEXTURE_CACHE_SOURCE", None)
        env.pop("VIBEDEN_VK_RASTERIZER_SOURCE", None)
        env.pop("VIBEDEN_GPU_SOURCE", None)
        env.pop("VIBEDEN_MEMORY_SOURCE", None)
        if extra_env:
            env.update(extra_env)
        env.update(inputs)
        try:
            outcome = run_case(binary, spec, env, directory / f"case-{index:02d}.log")
        except ExecutorError as error:
            raise ExecutorError(f"{name}: {error}") from error
        if outcome == "kill":
            failed.append(name)
    return len(cases), failed


EXIT_PROTOCOL = None


def controls():
    """The executor must classify known endings correctly before any mutation result is trusted."""
    global EXIT_PROTOCOL
    EXIT_PROTOCOL = run_controls(OUT / "controls", clean_env())


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    controls()
    if sys.argv[1:] == ["--controls"]:
        return
    baseline = OUT / "baseline"
    if baseline.exists():
        shutil.rmtree(baseline)
    baseline.mkdir()
    baseline_binary = compile_binary(baseline)
    baseline_objs = {
        src: (baseline / f"{obj_stem(src)}.o", dep_paths(baseline / f"{obj_stem(src)}.d"))
        for src in SOURCES
    }
    total, failed = exercise(baseline_binary, baseline)
    print(f"== baseline: {len(failed)}/{total} isolated cases failed", flush=True)
    if failed:
        raise RuntimeError(f"baseline failures: {failed}")
    report = []
    requested = set(sys.argv[1:])
    names = {item[0] for item in MUTATIONS} | {item[0] for item in SOURCE_MUTATIONS}
    if requested - names:
        raise RuntimeError(f"unknown mutation: {requested - names}")
    for name, file, pattern, replacement, *expected_count in MUTATIONS:
        if requested and name not in requested:
            continue
        directory = OUT / name
        if directory.exists():
            shutil.rmtree(directory)
        directory.mkdir()
        source = (ROOT / "src" / file).read_text()
        changed, count = re.subn(pattern, lambda _: replacement, source, flags=re.S)
        expected = expected_count[0] if expected_count else 1
        if count != expected or source == changed:
            raise RuntimeError(f"{name}: mutation applied {count} times, expected {expected}")
        target = directory / file
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(changed)
        # Build/listing failures propagate and never count as kills.
        total, failed = exercise(compile_binary(directory, baseline_objs, file), directory)
        print(f"== {name}: compiled; {len(failed)}/{total} cases killed it (each alone)", flush=True)
        for case in failed:
            print(f"   FAIL  {case}", flush=True)
        if not failed:
            raise RuntimeError(f"SURVIVED: {name}")
        report.append({"mutation": name, "cases_run": total, "killed_by": failed})
        (OUT / "results.json").write_text(json.dumps(report, indent=2) + "\n")
    for name, env_var, file, pattern, replacement, *expected_count in SOURCE_MUTATIONS:
        if requested and name not in requested:
            continue
        directory = OUT / name
        if directory.exists():
            shutil.rmtree(directory)
        directory.mkdir()
        source = (ROOT / "src" / file).read_text()
        changed, count = re.subn(pattern, lambda _: replacement, source, flags=re.S)
        expected = expected_count[0] if expected_count else 1
        if count != expected or source == changed:
            raise RuntimeError(f"{name}: mutation applied {count} times, expected {expected}")
        target = directory / Path(file).name
        target.write_text(changed)
        total, failed = exercise(baseline_binary, directory, {env_var: str(target)})
        print(f"== {name}: source copy; {len(failed)}/{total} cases killed it (each alone)", flush=True)
        for case in failed:
            print(f"   FAIL  {case}", flush=True)
        if not failed:
            raise RuntimeError(f"SURVIVED: {name}")
        report.append({"mutation": name, "cases_run": total, "killed_by": failed})
        (OUT / "results.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"policy mutants: {len(report)} applied, compiled and killed", flush=True)


if __name__ == "__main__":
    try:
        main()
    except (ExecutorError, subprocess.CalledProcessError, RuntimeError) as error:
        # No completion line is printed: an executor error is never a valid round.
        print(f"EXECUTOR ERROR: {error}", file=sys.stderr, flush=True)
        sys.exit(2)

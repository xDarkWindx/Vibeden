# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutate copies; compile each; run every target alone; count only normal assertion failures as kills.

Signals, unexpected exceptions, empty selections and tool failures are executor errors (exit 2)."""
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
MIRROR = "video_core/buffer_cache/held_write_mirror.h"
DSK = "video_core/diag_skip.h"
DCE = "video_core/diag_ceiling.h"
GTP = "video_core/gpu_thread_placement.h"
RTB = "video_core/buffer_cache/read_traps.h"
RTC = "core/read_trap_pages.h"
RDL = "video_core/buffer_cache/read_downloads.h"
FCE = "video_core/flush_clean_on_e.h"
OL = "video_core/occl_lean.h"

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
    ("held-answer-projection-inverted", REGISTRY, r'Sel\(resolution, "held_write_answer"\)\.mode >= 1;', 'Sel(resolution, "held_write_answer").mode == 0;'),
    ("held-answer-projection-reads-lists", REGISTRY, r'Sel\(resolution, "held_write_answer"\)\.mode >= 1;', 'Sel(resolution, "gpu_written_lists").mode == 1;'),
    ("held-answer-mirror-classified-compat", REGISTRY, r'\{"mirror", "experimental",', '{"mirror", "compat",'),
    ("held-answer-mirror-note-missing", REGISTRY, r'"new default: a held answer comes from a lock-free page bitmap, not from the buffer cache lock; A/B against lock "\n     "owed before main"', '""'),
    # held_write_answer (docs/draw-path-plan.md 11), the pure plan of the guest thread.
    ("hwa-mirror-read-in-lock-mode", HWA, re.escape("    if (policy_mirror) {\n        switch"), "    if (policy_mirror || true) {\n        switch"),
    ("hwa-covered-still-asks-the-lock", HWA, re.escape("case HeldMirrorAnswer::Covered:\n        case HeldMirrorAnswer::CoveredClean:\n            return {.ask_locked = false, .remember_page = false};"), "case HeldMirrorAnswer::Covered:\n            return {.ask_locked = true, .remember_page = false};\n        case HeldMirrorAnswer::CoveredClean:\n            return {.ask_locked = false, .remember_page = false};"),
    ("hwa-mirror-remembers-the-page", HWA, re.escape("case HeldMirrorAnswer::NotCovered:\n            return {.ask_locked = true, .remember_page = false};"), "case HeldMirrorAnswer::NotCovered:\n            return {.ask_locked = true, .remember_page = true};"),
    ("hwa-mirror-uses-the-last-page", HWA, re.escape("case HeldMirrorAnswer::NotCovered:\n            return {.ask_locked = true, .remember_page = false};"), "case HeldMirrorAnswer::NotCovered:\n            return {.ask_locked = !same_page_as_last_held, .remember_page = false};"),
    ("hwa-lock-ignores-the-last-page", HWA, re.escape("return {.ask_locked = !same_page_as_last_held, .remember_page = true};"), "return {.ask_locked = !same_page_as_last_held || true, .remember_page = true};"),
    ("hwa-lock-forgets-the-page", HWA, re.escape("return {.ask_locked = !same_page_as_last_held, .remember_page = true};"), "return {.ask_locked = !same_page_as_last_held, .remember_page = false};"),
    ("hwa-no-mirror-treated-as-not-covered", HWA, re.escape("case HeldMirrorAnswer::NoMirror:\n            break;"), "case HeldMirrorAnswer::NoMirror:\n            return {.ask_locked = true, .remember_page = false};"),
    # held_write_answer, EXP35 (docs/critical-path-study.md 10.53 item 2, 10.54): the two collect modes.
    ("hwa-collect-projection-mirror-only", REGISTRY, r'Sel\(resolution, "held_write_answer"\)\.mode >= 1;', 'Sel(resolution, "held_write_answer").mode == 1;'),
    ("hwa-collect-mode-index-shifted", REGISTRY, r'static_cast<HeldWriteAnswer>\(Sel\(resolution, "held_write_answer"\)\.mode\)', 'static_cast<HeldWriteAnswer>(Sel(resolution, "held_write_answer").mode == 3 ? 2 : Sel(resolution, "held_write_answer").mode)'),
    ("hwa-collect-all-window-not-said", REGISTRY, r'applied at the "\n     "next InvalidateGPUCache \(window: a page written mid-list', 'applied "\n     "later (window: a page written mid-list'),
    ("hwa-collect-off-collects", HWA, re.escape("if (mode == CollectMode::Off || address == 0 || size == 0) {"), "if (address == 0 || size == 0) {"),
    ("hwa-collect-zero-size-collected", HWA, re.escape("if (mode == CollectMode::Off || address == 0 || size == 0) {"), "if (mode == CollectMode::Off || address == 0 || (size == 0 && false)) {"),
    ("hwa-collect-zero-address-collected", HWA, re.escape("if (mode == CollectMode::Off || address == 0 || size == 0) {"), "if (mode == CollectMode::Off || (address == 0 && false) || size == 0) {"),
    ("hwa-collect-clean-without-lists", HWA, re.escape("if (mode == CollectMode::Clean && !lists_active) {"), "if (mode == CollectMode::Clean && !lists_active && false) {"),
    ("hwa-collect-list-page-collected", HWA, re.escape("    if (listed()) {\n        return false;"), "    if (listed() && false) {\n        return false;"),
    ("hwa-collect-clean-ignores-gpu-written", HWA, re.escape("return mode == CollectMode::All || !gpu_written();"), "return mode == CollectMode::All || !gpu_written() || true;"),
    ("hwa-collect-all-reads-gpu-written", HWA, re.escape("return mode == CollectMode::All || !gpu_written();"), "return !gpu_written();"),
    ("hwa-collect-not-rechecked", MIRROR, re.escape("    void NoteCollected(std::uint64_t address, std::uint64_t size) {\n        NoteAnswered(address, size);"), "    void NoteCollected(std::uint64_t address, std::uint64_t size) {\n        (void)address;\n        (void)size;"),
    ("hwa-any-listed-ignores-list", MIRROR, re.escape("return listed.Any(address, size);"), "return allowed.Any(address, size);"),
    # docs/critical-path-study.md 10.65.1 piece 4: the clean page of a collected write, the whole-page range, the memo's recheck.
    ("hwa-covered-clean-asks-the-lock", HWA, re.escape("        case HeldMirrorAnswer::Covered:\n        case HeldMirrorAnswer::CoveredClean:\n"), "        case HeldMirrorAnswer::CoveredClean:\n            return {.ask_locked = true, .remember_page = false};\n        case HeldMirrorAnswer::Covered:\n"),
    ("hwa-clean-all-without-lists", HWA, re.escape("return lists_active && !gpu_written();"), "return (lists_active || true) && !gpu_written();"),
    ("hwa-clean-all-ignores-gpu-written", HWA, re.escape("return lists_active && !gpu_written();"), "return lists_active && (!gpu_written() || true);"),
    ("hwa-clean-off-clean", HWA, re.escape("    case CollectMode::Off:\n        break;\n    }\n    return false;"), "    case CollectMode::Off:\n        break;\n    }\n    return true;"),
    ("hwa-whole-page-unaligned", HWA, re.escape("return size == 4096 && (address & 4095) == 0;"), "return size == 4096 && ((address & 4095) == 0 || true);"),
    ("hwa-whole-page-any-size", HWA, re.escape("return size == 4096 && (address & 4095) == 0;"), "return size >= 2048 && (address & 4095) == 0;"),
    ("hwa-memo-kept-again", MIRROR, re.escape("answers.ranges[answers.count - 1].address == address && answers.ranges[answers.count - 1].size == size) {"), "answers.ranges[answers.count - 1].address == address && answers.ranges[answers.count - 1].size == size && false) {"),
    ("hwa-memo-dedup-any-range", MIRROR, re.escape("answers.ranges[answers.count - 1].address == address && answers.ranges[answers.count - 1].size == size) {"), "answers.ranges[answers.count - 1].size == size) {"),
    ("hwa-memo-not-kept", MIRROR, re.escape("        mirror.NoteAnswered(address, size);\n    }"), "        (void)mirror;\n    }"),
    ("hwa-list-pages-keeps-memo", MIRROR, re.escape("        SessionCleanMemoGpuEpoch().fetch_add(1, std::memory_order_release);\n"), ""),
    ("hwa-pending-mirror-null", MIRROR, re.escape("        return PendingHeldAnswers().mirror;"), "        return nullptr;"),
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
    ("e2sb-default-zpass", REGISTRY, r'kE2SamplesBudgetModes, 0,', 'kE2SamplesBudgetModes, 1,'),
    ("e2sb-zpass-classified-compat", REGISTRY, r'\{"e2-2a", "experimental",', '{"e2-2a", "compat",'),
    ("e2sb-full-named-underscore", REGISTRY, r'\{"e2-2", "experimental",', '{"e2_2", "experimental",'),
    ("e2sb-full-note-missing", REGISTRY, r'"experiment: e2-2a plus a packet paid at the limit of a tail\'s steps or reports instead of a lend; the samples "\n     "counter then seals on the render thread"', '""'),
    ("e2sb-projection-reads-neighbour", REGISTRY, r'static_cast<E2SamplesBudget>\(Sel\(resolution, "e2_samples_budget"\)\.mode\)', 'static_cast<E2SamplesBudget>(Sel(resolution, "diag_ceiling").mode)'),
    ("e2sb-enum-order-swapped", REGISTRY, r'Off = 0, Zpass = 1, Full = 2', 'Off = 0, Zpass = 2, Full = 1'),
    # flush_clean_on_e (docs/critical-path-study.md 10.60), the registry entry and the projection. Each mutant keeps the use of
    # what it neutralises (-Werror: an unused parameter does not compile and the executor counts it as an error).
    ("fce-default-on", REGISTRY, r'kFlushCleanOnEModes, 0,', 'kFlushCleanOnEModes, 1,'),
    ("fce-on-classified-compat", REGISTRY, r'\{"on", "experimental",\n     "experiment: render_thread=on only; a flush E', '{"on", "compat",\n     "experiment: render_thread=on only; a flush E'),
    ("fce-on-named-true", REGISTRY, r'\{"on", "experimental",\n     "experiment: render_thread=on only; a flush E', '{"true", "experimental",\n     "experiment: render_thread=on only; a flush E'),
    ("fce-on-note-missing", REGISTRY, r'"experiment: render_thread=on only; a flush E finds clean \(no GPU-written page, no report, no image with R caught "\n     "up\) is answered without catching R up; a page the GPU is about to write is marked by E first"', '""'),
    ("fce-projection-reads-neighbour", REGISTRY, r'static_cast<FlushCleanOnE>\(Sel\(resolution, "flush_clean_on_e"\)\.mode\)', 'static_cast<FlushCleanOnE>(Sel(resolution, "e2_samples_budget").mode)'),
    ("fce-enum-order-swapped", REGISTRY, r'enum class FlushCleanOnE : std::uint8_t \{ Off = 0, On = 1 \};', 'enum class FlushCleanOnE : std::uint8_t { Off = 1, On = 0 };'),
    # flush_clean_on_e: the pure decision, the counters and the line.
    ("fce-off-answers", FCE, r'if \(mode == Mode::Off \|\|', 'if ((mode == Mode::Off && false) ||'),
    ("fce-off-thread-answers", FCE, r'\|\| !on_engine \|\|', '|| (!on_engine && false) ||'),
    ("fce-zero-address-tested", FCE, r'\|\| addr == 0 \|\|', '|| (addr == 0 && false) ||'),
    ("fce-zero-size-tested", FCE, r'\|\| size == 0 \|\|', '|| (size == 0 && false) ||'),
    ("fce-no-half-answers", FCE, r'\|\| !halves\.Any\(\)\) \{', '|| (!halves.Any() && false)) {'),
    ("fce-buffer-ignored", FCE, r'if \(halves\.buffer && written\(addr, size\)\) \{', 'if (halves.buffer && (written(addr, size) && false)) {'),
    ("fce-buffer-asked-unasked", FCE, r'if \(halves\.buffer && written\(addr, size\)\) \{', 'if ((halves.buffer || true) && written(addr, size)) {'),
    ("fce-query-ignored", FCE, r'if \(halves\.query && report\(addr, size\)\) \{', 'if (halves.query && (report(addr, size) && false)) {'),
    ("fce-query-asked-unasked", FCE, r'if \(halves\.query && report\(addr, size\)\) \{', 'if ((halves.query || true) && report(addr, size)) {'),
    ("fce-texture-behind-ignored", FCE, r'if \(behind\(\)\) \{', 'if (behind() && false) {'),
    ("fce-texture-image-ignored", FCE, r'if \(image\(addr, size\)\) \{', 'if (image(addr, size) && false) {'),
    ("fce-texture-image-before-behind", FCE, r'if \(behind\(\)\) \{\n            return Verdict::HeldTextureBehind;\n        \}\n        if \(image\(addr, size\)\) \{\n            return Verdict::HeldTextureImage;\n        \}', 'if (image(addr, size)) {\n            return Verdict::HeldTextureImage;\n        }\n        if (behind()) {\n            return Verdict::HeldTextureBehind;\n        }'),
    ("fce-texture-unasked", FCE, r'if \(halves\.texture\) \{', 'if (halves.texture || true) {'),
    ("fce-query-before-buffer", FCE, r'    if \(halves\.buffer && written\(addr, size\)\) \{\n        return Verdict::HeldBuffer;\n    \}\n    if \(halves\.query && report\(addr, size\)\) \{\n        return Verdict::HeldQuery;\n    \}\n', '    if (halves.query && report(addr, size)) {\n        return Verdict::HeldQuery;\n    }\n    if (halves.buffer && written(addr, size)) {\n        return Verdict::HeldBuffer;\n    }\n'),
    ("fce-note-counts-untested", FCE, r'if \(verdict == Verdict::NotTested\) \{\n            return;\n        \}', 'if (verdict == Verdict::NotTested && false) {\n            return;\n        }'),
    ("fce-note-skip-not-tested", FCE, r'Add\(tested, 1\);\n        switch', 'Add(tested, verdict == Verdict::Skip ? 0 : 1);\n        switch'),
    ("fce-note-query-as-buffer", FCE, r'case Verdict::HeldQuery:\n            Add\(held_query, 1\);', 'case Verdict::HeldQuery:\n            Add(held_buffer, 1);'),
    ("fce-note-image-as-behind", FCE, r'case Verdict::HeldTextureImage:\n            Add\(held_texture_image, 1\);', 'case Verdict::HeldTextureImage:\n            Add(held_texture_behind, 1);'),
    ("fce-take-keeps-skipped", FCE, r's\.skipped = take\(skipped\);', 's.skipped = skipped.load(std::memory_order_relaxed);'),
    ("fce-take-drops-other-thread", FCE, r's\.other_thread = take\(other_thread\);', 'take(other_thread);'),
    ("fce-line-swaps-held", FCE, r'", query " \+\n           per_second\(c\.held_query\)', '", query " +\n           per_second(c.held_buffer)'),
    ("fce-name-on-wrong", FCE, r'return mode == Mode::On \? "on" : "off";', 'return mode == Mode::On ? "yes" : "off";'),
    ("fce-enum-order-swapped-pure", FCE, r'enum class Mode : unsigned char \{ Off = 0, On = 1 \};', 'enum class Mode : unsigned char { Off = 1, On = 0 };'),
    # The retired e2_draw_path (docs/critical-path-study.md 10.55): an entry with its name back makes it a valid policy.
    ("retired-e2-draw-path-named", REGISTRY, r'Machine::Entry, 26> kEntries\{\{', 'Machine::Entry, 27> kEntries{{\n    {"e2_draw_path", kE2SamplesBudgetModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},'),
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
    ("mqr-default-exact", REGISTRY, r'kMacroQueryReadsModes, 1,', 'kMacroQueryReadsModes, 0,'),
    ("mqr-projection-always-exact", REGISTRY, r'const bool macro_query_reads_stale = Sel\(resolution, "macro_query_reads"\)\.mode == 1;', 'const bool macro_query_reads_stale = false;'),
    ("mqr-projection-reads-capture-compat", REGISTRY, r'const bool macro_query_reads_stale = Sel\(resolution, "macro_query_reads"\)\.mode == 1;', 'const bool macro_query_reads_stale = Sel(resolution, "capture_compat").mode == 1;'),
    ("mqr-stale-classified-compat", REGISTRY, r'\{"stale", "experimental",', '{"stale", "compat",'),
    ("mqr-note-missing", REGISTRY, r'"default since draw-path-plan\.md 32\.215, relaxed, declared: a macro\'s read of a counter report does not catch the "\n     "render thread up when only reports touched its page \(render_thread=on; inactive otherwise, said in the log\); "\n     "counted"', '""'),
    ("mqr-forced-by-render-thread", REGISTRY, r'const bool macro_query_reads_stale = Sel\(resolution, "macro_query_reads"\)\.mode == 1;', 'const bool macro_query_reads_stale = Sel(resolution, "macro_query_reads").mode == 1 || Sel(resolution, "render_thread").mode == 3;'),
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
    # Anchored on the lambda: entry.clean.ForEachInRange (CleanIn) shares the prefix.
    ("rdl-land-ignores-clean", RDL, r'entry\.clean\.ForEach\(\[', 'entry.land.ForEach(['),
    # 32.186 step 2: trap-async has its name and its class.
    # The names are aligned by clang-format: the spaces before the '?' vary.
    ("rtb-active-every-channel", RTB, r'return policy_trap && !async_buffer_downloads;', 'return policy_trap && (async_buffer_downloads || true);'),
    ("rtb-arm-never-recorded", RTB, r'if \(armed != 0\) \{\n            ranges\.Add', 'if (false) {\n            ranges.Add'),
    ("rtb-arm-whole-range", RTB, r'if \(lower > next\) \{', 'if (false) {'),
    ("rtb-forget-nothing", RTB, r'ranges\.Subtract\(begin, end - begin\);', '(void)begin;\n        (void)end;'),
    ("rtb-area-ignores-texture", RTB, r'if \(texture\) \{\n        area = \*texture;', 'if (false) {\n        area = *texture;'),
    ("rtb-area-no-buffer-flush", RTB, r'area\.preemtive = false;', 'area.preemtive = true;'),
    ("rtb-area-unaligned", RTB, r'\.start_address = Common::AlignDown\(address, PAGE_SIZE\),', '.start_address = address,'),
    ("rtc-selective-with-reactive", RTC, r'return active && !reactive_flushing && fastmem && !nce;', 'return active && (reactive_flushing || true) && fastmem && !nce;'),
    ("rtc-selective-under-nce", RTC, r'return active && !reactive_flushing && fastmem && !nce;', 'return active && !reactive_flushing && fastmem && (nce || true);'),
    ("rtc-asks-always", RTC, r'return !selective \|\| armed;', 'return selective || !selective || armed;'),
    ("rtc-arm-uncached", RTC, r'if \(!is_cached\(page\) \|\| !pages\.insert\(page\)\.second\)', 'if ((is_cached(page) || true) && !pages.insert(page).second)'),
    ("rtc-disarm-keeps-protection", RTC, r'unprotect\(\*it\);', '(void)unprotect;'),
    ("rtc-disarm-stale-count", RTC, r'\+\+disarmed;\n        \}\n        count\.store\(pages\.size\(\), std::memory_order_relaxed\);', '++disarmed;\n        }'),
    ("rtc-reprotect-nothing", RTC, r'protect\(\*it\);\n            \+\+protected_pages;', '(void)protect;\n            ++protected_pages;'),
    # 32.188: the early downloads (trap-early, trap-early-check): the helpers, the fresh bytes, the newest entry, the bound.
    ("rdl-fresh-is-landing", RDL, r'entry\.clean\.ForEachInRange\(addr, size, fresh\);', 'entry.land.ForEachInRange(addr, size, fresh);'),
    ("rdl-fresh-whole-entry", RDL, r'entry\.clean\.ForEachInRange\(addr, size, fresh\);', 'entry.clean.ForEachInRange(addr, size + 0x40, fresh);'),
    ("rdl-newest-is-oldest", RDL, r'if \(entry\.land\.Intersects\(addr, size\)\) \{\n                newest = Newest\{entry\.tick, entry\.early\};', 'if (entry.land.Intersects(addr, size) && newest.tick == 0) {\n                newest = Newest{entry.tick, entry.early};'),
    ("rdl-newest-by-clean", RDL, r'if \(entry\.land\.Intersects\(addr, size\)\) \{', 'if (entry.clean.Intersects(addr, size)) {'),
    ("rdl-budget-no-entry-bound", RDL, r'entries_in_flight < kMaxEntries && ', 'entries_in_flight <= kMaxEntries && '),
    ("rdl-budget-ignores-frame", RDL, r'bytes <= kBytesPerFrame - frame_bytes', 'bytes <= kBytesPerFrame'),
    ("rdl-budget-not-reset", RDL, r'void NewFrame\(\) \{\n        frame_bytes = 0;', 'void NewFrame() {\n        frame_bytes = frame_bytes;'),
    # D1 (critical-path-study.md 10.42): the landing over CPU writes still held.
    ("rdl-d1-early-ignores-held", RDL, r'if \(entry\.early && !held\.empty\(\)\) \{', 'if (false) {'),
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
    # occl_lean (docs/critical-path-study.md 10.65.2), the registry entry and the projection. Each mutant keeps the use of
    # what it neutralises (-Werror), so a kill is an assertion, not an executor error.
    ("ol-default-on", REGISTRY, r'kOcclLeanModes, 0,', 'kOcclLeanModes, 3,'),
    ("ol-projection-reads-neighbour", REGISTRY, r'static_cast<OcclLean>\(Sel\(resolution, "occl_lean"\)\.mode\)', 'static_cast<OcclLean>(Sel(resolution, "flush_clean_on_e").mode)'),
    ("ol-on-classified-compat", REGISTRY, r'\{"on", "experimental",\n     "experiment: render_thread=on only; a colour-off', '{"on", "compat",\n     "experiment: render_thread=on only; a colour-off'),
    ("ol-dry-named-lean", REGISTRY, r'\{"dry", "experimental"', '{"lean", "experimental"'),
    # occl_lean: the registers' verdict.
    ("ol-regs-direct-ignored", OL, r'writes = regs\.rt_has_format\[index\] && mask_of\(index\) != 0;', 'writes = regs.rt_has_format[index] && mask_of(index) != 0 && false;'),
    ("ol-regs-mapped-ignored", OL, r'writes = target < kTargets && regs\.rt_has_format\[target\] && mask_of\(slot\) != 0;', 'writes = target < kTargets && regs.rt_has_format[target] && mask_of(slot) != 0 && false;'),
    ("ol-regs-mapped-by-slot", OL, r'writes = target < kTargets && regs\.rt_has_format\[target\]', 'writes = target < kTargets && regs.rt_has_format[slot]'),
    ("ol-regs-common-ignored", OL, r'regs\.color_masks\[regs\.color_mask_common \? 0 : slot\]', 'regs.color_masks[(regs.color_mask_common && false) ? 0 : slot]'),
    ("ol-regs-high-bits-write", OL, r'\] & 0xFU;', '] & 0xFFU;'),
    ("ol-regs-a2c-ignored", OL, r'\.refused = regs\.alpha_to_coverage \|\|', '.refused = (regs.alpha_to_coverage && false) ||'),
    ("ol-regs-a2o-ignored", OL, r'\|\| regs\.alpha_to_one \|\|', '|| (regs.alpha_to_one && false) ||'),
    ("ol-regs-d3d-always-live", OL, r'&& regs\.alpha_test_func != kAlwaysD3D;', '&& (regs.alpha_test_func != kAlwaysD3D || true);'),
    ("ol-regs-test-off-live", OL, r'regs\.alpha_test_enabled && regs\.alpha_test_func != kAlwaysGL', '(regs.alpha_test_enabled || true) && regs.alpha_test_func != kAlwaysGL'),
    ("ol-regs-counting-needs-colour-off", OL, r'\.counting = regs\.counting,', '.counting = regs.counting && writes,'),
    # occl_lean: the pipeline's class.
    ("ol-class-no-pixel-ignored", OL, r'if \(!facts\.has_pixel\) \{', 'if (!facts.has_pixel && false) {'),
    ("ol-class-mesh-ignored", OL, r'if \(facts\.mesh\) \{', 'if (facts.mesh && false) {'),
    ("ol-class-alpha-key-ignored", OL, r'if \(!facts\.key_alpha_test_always \|\|', 'if ((!facts.key_alpha_test_always && false) ||'),
    ("ol-class-dual-source-ignored", OL, r'\|\| facts\.dual_source_blend\) \{', '|| (facts.dual_source_blend && false)) {'),
    ("ol-class-discard-ignored", OL, r'if \(pixel\.uses_demote_to_helper_invocation\) \{', 'if (pixel.uses_demote_to_helper_invocation && false) {'),
    ("ol-class-depth-ignored", OL, r'if \(pixel\.stores_frag_depth \|\|', 'if ((pixel.stores_frag_depth && false) ||'),
    ("ol-class-sample-mask-ignored", OL, r'\|\| pixel\.stores_sample_mask\) \{', '|| (pixel.stores_sample_mask && false)) {'),
    ("ol-class-depth-before-discard", OL, r'    if \(pixel\.uses_demote_to_helper_invocation\) \{\n        return PipelineClass::Discards;\n    \}\n    if \(pixel\.stores_frag_depth \|\| pixel\.stores_sample_mask\) \{\n        return PipelineClass::DepthOrMask;\n    \}\n', '    if (pixel.stores_frag_depth || pixel.stores_sample_mask) {\n        return PipelineClass::DepthOrMask;\n    }\n    if (pixel.uses_demote_to_helper_invocation) {\n        return PipelineClass::Discards;\n    }\n'),
    ("ol-stores-read-ssbo", OL, r'storage_buffers_descriptors\) \{\n        if \(desc\.is_written\) \{', 'storage_buffers_descriptors) {\n        if (desc.is_written || true) {'),
    ("ol-stores-ssbo-ignored", OL, r'storage_buffers_descriptors\) \{\n        if \(desc\.is_written\) \{', 'storage_buffers_descriptors) {\n        if (desc.is_written && false) {'),
    ("ol-stores-image-ignored", OL, r'pixel\.image_descriptors\) \{\n        if \(desc\.is_written\) \{', 'pixel.image_descriptors) {\n        if (desc.is_written && false) {'),
    ("ol-stores-image-buffer-ignored", OL, r'image_buffer_descriptors\) \{\n        if \(desc\.is_written\) \{', 'image_buffer_descriptors) {\n        if (desc.is_written && false) {'),
    ("ol-stores-global-ignored", OL, r'return pixel\.stores_global_memory \|\|', 'return (pixel.stores_global_memory && false) ||'),
    ("ol-stores-subword-ignored", OL, r'\|\| pixel\.uses_global_subword_write \|\|', '|| (pixel.uses_global_subword_write && false) ||'),
    ("ol-stores-s32-max-ignored", OL, r'pixel\.uses_atomic_s32_max;', '(pixel.uses_atomic_s32_max && false);'),
    # occl_lean: the vertex side's comparison.
    ("ol-vs-split-body-ignored", OL, r'full\.split_body != sibling\.split_body', '(full.split_body != sibling.split_body && false)'),
    ("ol-vs-descriptor-buffer-ignored", OL, r'full\.descriptor_buffer != sibling\.descriptor_buffer', '(full.descriptor_buffer != sibling.descriptor_buffer && false)'),
    ("ol-vs-uniform-mask-ignored", OL, r'full\.uniform_masks\[stage\] != sibling\.uniform_masks\[stage\]', '(full.uniform_masks[stage] != sibling.uniform_masks[stage] && false)'),
    ("ol-vs-uniform-size-ignored", OL, r'full\.uniform_sizes\[stage\] != sibling\.uniform_sizes\[stage\]', '(full.uniform_sizes[stage] != sibling.uniform_sizes[stage] && false)'),
    ("ol-vs-cbuf-mask-ignored", OL, r'x\.constant_buffer_mask != y\.constant_buffer_mask', '(x.constant_buffer_mask != y.constant_buffer_mask && false)'),
    ("ol-vs-storage-offset-ignored", OL, r'p\.cbuf_offset != q\.cbuf_offset \|\| p\.is_written', '(p.cbuf_offset != q.cbuf_offset && false) || p.is_written'),
    ("ol-vs-storage-indirect-ignored", OL, r'p\.indirect_offset != q\.indirect_offset', '(p.indirect_offset != q.indirect_offset && false)'),
    ("ol-vs-texture-program-ignored", OL, r'p\.index_program != q\.index_program', '(p.index_program != q.index_program && false)'),
    ("ol-vs-texture-type-ignored", OL, r'p\.type != q\.type', '(p.type != q.type && false)'),
    ("ol-vs-image-count-ignored", OL, r'Shader::NumDescriptors\(x\.image_descriptors\) != Shader::NumDescriptors\(y\.image_descriptors\)', '(Shader::NumDescriptors(x.image_descriptors) != Shader::NumDescriptors(y.image_descriptors) && false)'),
    ("ol-vs-index-programs-ignored", OL, r'x\.index_programs != y\.index_programs', '(x.index_programs != y.index_programs && false)'),
    ("ol-vs-skips-geometry", OL, r'for \(std::size_t stage = 0; stage < kVertexStages; \+\+stage\)', 'for (std::size_t stage = 0; stage + 1 < kVertexStages; ++stage)'),
    ("ol-vs-compares-pixel", OL, r'inline constexpr std::size_t kVertexStages = 4;', 'inline constexpr std::size_t kVertexStages = 5;'),
    ("ol-vs-short-accepted", OL, r'return false; // not a graphics', 'return true; // not a graphics'),
    # occl_lean: the pixel stage's resources, the counters and the line.
    ("ol-res-uniforms-not-counted", OL, r'\+\+uniforms;', 'uniforms += 0;'),
    ("ol-res-images-left-out", OL, r'\+\n                Shader::NumDescriptors\(pixel\.image_descriptors\)', '+\n                0 * Shader::NumDescriptors(pixel.image_descriptors)'),
    ("ol-res-programs-as-storage", OL, r'pixel\.index_programs\.size\(\)\};', 'pixel.storage_buffers_descriptors.size()};'),
    ("ol-add-overwrites", OL, r'cell\.store\(cell\.load\(std::memory_order_relaxed\) \+ value', 'cell.store(0 * cell.load(std::memory_order_relaxed) + value'),
    ("ol-take-total-not-difference", OL, r'const std::uint64_t delta = now - seen;', 'const std::uint64_t delta = now - 0 * seen;'),
    ("ol-take-forgets-last", OL, r'            seen = now;\n', '            (void)now;\n'),
    ("ol-take-counting-reads-draws", OL, r's\.counting = take\(cells\.counting, last\.counting\);', 's.counting = take(cells.draws, last.counting);'),
    ("ol-note-lean-other-class", OL, r'        NoteClass\(PipelineClass::Lean\);\n', '        NoteClass(PipelineClass::Stores);\n'),
    ("ol-line-not-per-second", OL, r'seconds > 0\.0 \? static_cast<double>\(value\) / seconds : 0\.0', 'seconds > 0.0 ? static_cast<double>(value) : 0.0'),
    ("ol-line-average-off-by-one", OL, r'static_cast<double>\(sum\) / static_cast<double>\(lean\)', 'static_cast<double>(sum) / static_cast<double>(lean + 1)'),
    ("ol-line-drops-first-refusal", OL, r'for \(std::size_t i = 1; i < kClasses; \+\+i\) \{\n        refused', 'for (std::size_t i = 2; i < kClasses; ++i) {\n        refused'),
    ("ol-name-verify-wrong", OL, r'return "verify";', 'return "check";'),


]


def compile_binary(directory):
    binary = directory / "ph"
    binary.unlink(missing_ok=True)
    command = [os.environ.get("CXX", "g++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-pthread", "-O1",
               "-I", str(directory), "-I", str(ROOT / "tools/list-diag-harness/stub"), "-I", str(ROOT / "src"),
               str(ROOT / "src/tests/common/policy.cpp"), str(ROOT / "src/tests/common/policy_session_peer.cpp"),
               str(ROOT / "src/tests/video_core/compute_write_order.cpp"),
               str(ROOT / "src/tests/video_core/native_acquire_fences.cpp"),
               str(ROOT / "src/tests/video_core/pipeline_cache_owner.cpp"),
               str(ROOT / "src/tests/video_core/held_write_answer.cpp"),
               str(ROOT / "src/tests/video_core/diag_skip.cpp"),
               str(ROOT / "src/tests/video_core/diag_ceiling.cpp"),
               str(ROOT / "src/tests/video_core/gpu_thread_placement.cpp"),
               str(ROOT / "src/tests/video_core/read_traps.cpp"),
               str(ROOT / "src/tests/core/read_trap_pages.cpp"),
               str(ROOT / "src/tests/video_core/read_downloads.cpp"),
               str(ROOT / "src/tests/video_core/flush_clean_on_e.cpp"),
               str(ROOT / "src/tests/video_core/occl_lean.cpp"),
               "-lCatch2Main", "-lCatch2", "-o", str(binary)]
    with (directory / "build.log").open("w") as log:
        subprocess.run(command, check=True, stdout=log, stderr=subprocess.STDOUT)
    return binary


def targets(binary):
    listing = subprocess.run([str(binary), "[policy-pure]", "--list-tests", "--verbosity", "quiet"],
                             check=True, text=True, stdout=subprocess.PIPE).stdout.strip().splitlines()
    if not listing or any(not name.startswith(("policy", "compute write order")) for name in listing):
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


def exercise(binary, directory):
    failed = []
    cases = targets(binary)
    for index, (name, spec, inputs) in enumerate(cases):
        env = clean_env()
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
    baseline.mkdir(exist_ok=True)
    total, failed = exercise(compile_binary(baseline), baseline)
    print(f"== baseline: {len(failed)}/{total} isolated cases failed", flush=True)
    if failed:
        raise RuntimeError(f"baseline failures: {failed}")
    report = []
    requested = set(sys.argv[1:])
    names = {item[0] for item in MUTATIONS}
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
        total, failed = exercise(compile_binary(directory), directory)
        print(f"== {name}: compiled; {len(failed)}/{total} cases killed it (each alone)", flush=True)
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

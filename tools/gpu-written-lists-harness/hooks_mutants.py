# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of the CPU write hooks of buffer_cache.h (docs/gpu-produced-data-plan.md 15.36 with 15.38) and of the
order of the positive read in vk_rasterizer.cpp (15.42 with 15.44), on the
bodies extract_hooks.py copies into cache_hooks.cpp. Each mutation is one exact replacement in a copy of the real
buffer_cache.h (found exactly once, or the executor stops with exit 2); the copy is extracted, built at -O2 and run.
A mutant is killed only by Catch2 assertion failures (exit code > 0 with "FAILED:" in the output and no signal); a
build failure, a crash or a run with no failed assertion that still exits non-zero is an executor error (exit 2).
The control (no mutation) must fail no case. The tools/common/header_mutants.py executor needs a header the test
includes; these bodies are extracted, so this script is its small counterpart.

Usage: python3 -I hooks_mutants.py [mutation-name...]"""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
CACHE = ROOT / "src" / "video_core" / "buffer_cache" / "buffer_cache.h"
TAG = "[gpu-written-hooks]"

CPU_WRITE_CALL = "    NoteCpuWriteApplied(device_addr, size);\n    WriteMemory(device_addr, size);\n"
CACHED_CALL = "    NoteCpuWriteApplied(device_addr, size);\n    // EDEN_LIST_DIAG (part blkcmp)"
MUTATIONS = {
    # BC3-B7 (docs/draw-path-plan.md 32.104): each writer that bypasses the CPU dirty bits tells the uniform keep table.
    "keep-inline-memory-not-noted": ("    InlineMemoryImplementation(dest_address, copy_size, inlined_buffer);\n    NoteGuestWrite(dest_address, copy_size);\n",
                                     "    InlineMemoryImplementation(dest_address, copy_size, inlined_buffer);\n"),
    "keep-inline-memory-wrong-extent": ("    InlineMemoryImplementation(dest_address, copy_size, inlined_buffer);\n    NoteGuestWrite(dest_address, copy_size);\n",
                                        "    InlineMemoryImplementation(dest_address, copy_size, inlined_buffer);\n    NoteGuestWrite(dest_address, copy_size + 1);\n"),
    "keep-dma-clear-not-noted": ("    NoteGuestWrite(cpu_dst_address, size);\n", ""),
    "keep-dma-clear-notes-words": ("    NoteGuestWrite(cpu_dst_address, size);\n", "    NoteGuestWrite(cpu_dst_address, amount);\n"),
    "dma-clear-checks-words": ("    const bool dest_dirty = IsRegionRegistered(cpu_dst_address, size);\n",
                               "    const bool dest_dirty = IsRegionRegistered(cpu_dst_address, amount);\n"),
    "dma-clear-ignores-discontinuity": (
        "    if (cpu_dst_address && gpu_memory->DeviceContiguousSize(dst_address, size) >= size) {\n"
        "        return DMAClearDevice(*cpu_dst_address, amount, value);\n"
        "    }\n",
        "    if (cpu_dst_address) {\n"
        "        return DMAClearDevice(*cpu_dst_address, amount, value);\n"
        "    }\n",
    ),
    "keep-dma-copy-not-noted": ("    NoteGuestWrite(cpu_dest_address, amount);\n    return true;", "    return true;"),
    "keep-dma-copy-notes-the-source": ("    NoteGuestWrite(cpu_dest_address, amount);\n    return true;", "    NoteGuestWrite(cpu_src_address, amount);\n    return true;"),
    "keep-download-not-noted": ("            device_memory.WriteBlockUnsafe(copy_device_addr, copy_mapped_memory, copy.size);\n            NoteGuestWrite(copy_device_addr, copy.size);\n",
                                "            device_memory.WriteBlockUnsafe(copy_device_addr, copy_mapped_memory, copy.size);\n"),
    "keep-download-wrong-extent": ("            device_memory.WriteBlockUnsafe(copy_device_addr, copy_mapped_memory, copy.size);\n            NoteGuestWrite(copy_device_addr, copy.size);\n",
                                   "            device_memory.WriteBlockUnsafe(copy_device_addr, copy_mapped_memory, copy.size);\n            NoteGuestWrite(copy_device_addr, copy.size + 1);\n"),
    "keep-immediate-download-not-noted": ("            device_memory.WriteBlockUnsafe(copy_device_addr, immediate_buffer.data(), copy.size);\n            NoteGuestWrite(copy_device_addr, copy.size);\n",
                                          "            device_memory.WriteBlockUnsafe(copy_device_addr, immediate_buffer.data(), copy.size);\n"),
    "keep-immediate-download-wrong-address": ("            device_memory.WriteBlockUnsafe(copy_device_addr, immediate_buffer.data(), copy.size);\n            NoteGuestWrite(copy_device_addr, copy.size);\n",
                                              "            device_memory.WriteBlockUnsafe(copy_device_addr, immediate_buffer.data(), copy.size);\n            NoteGuestWrite(buffer.CpuAddr(), copy.size);\n"),
    # CL-B9: the retirement in the common WriteMemory, which preservations also call.
    "retire-in-write-memory": ("void BufferCache<P>::WriteMemory(DAddr device_addr, u64 size) {\n",
                               "void BufferCache<P>::WriteMemory(DAddr device_addr, u64 size) {\n"
                               "    NoteCpuWriteApplied(device_addr, size);\n"),
    "no-retire-on-cpu-write": (CPU_WRITE_CALL, "    WriteMemory(device_addr, size);\n"),
    "no-retire-on-cached-write": (CACHED_CALL, "    // EDEN_LIST_DIAG (part blkcmp)"),
    # 15.40: the branch with no buffer is not held either.
    "no-retire-on-unregistered-write": ("            BackStats::Add(BackStats::shared.cpu_write_unregistered, 1);\n        }\n"
                                        "        // 15.40: not held either, it goes straight to guest memory; a list page may keep "
                                        "provenance after its buffer went.\n        NoteCpuWriteApplied(device_addr, size);\n",
                                        "            BackStats::Add(BackStats::shared.cpu_write_unregistered, 1);\n        }\n"),
    # 15.37: never at the held notice of OnCPUWrite.
    "retire-on-held-notice": ("            BackStats::Add(BackStats::shared.cpu_write_held, 1);\n        }\n        return true;",
                              "            BackStats::Add(BackStats::shared.cpu_write_held, 1);\n        }\n"
                              "        NoteCpuWriteApplied(device_addr, size);\n        return true;"),
    # CL-D16: the retirement must not depend on the branch that delegates to WriteMemory.
    "retire-only-when-not-delegated": (CACHED_CALL, "    // EDEN_LIST_DIAG (part blkcmp)"),
    "retire-ignores-the-policy": ("void BufferCache<P>::NoteCpuWriteApplied(DAddr device_addr, u64 size) {\n"
                                  "    if (!gpu_written_lists) {\n        return;\n    }\n",
                                  "void BufferCache<P>::NoteCpuWriteApplied(DAddr device_addr, u64 size) {\n"),
    # 15.36 (CL-D14): the statistics of the retirement.
    "retire-not-timed": ("BackStats::Add(lists.retire_ticks, BackStats::Stamp() - start);",
                         "BackStats::Add(lists.retire_ticks, 0 * start);"),
    "retire-every-write-searched": ("    if (!BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Full) || !gpu_written_registry.MeetsListPages(device_addr, size)) {",
                                    "    if (!BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Full)) {"),
    "retire-removed-not-counted": ("    BackStats::Add(lists.retire_removed, retired.removed ? 1 : 0);\n", ""),
    "retire-skipped-with-statistics": ("    const auto retired = gpu_written_registry.RetireCpuWrite(device_addr, size);",
                                       "    const VideoCommon::GpuWrittenRegistry::Retired retired{true, true};"),
    # 15.66 (LW-B1): the notice of OnCPUWrite leaves the write in flight for the completion after the store.
    "cpu-write-notice-not-in-flight": ("VideoCommon::GpuWrittenList::NoteCpuOverwriteNotice();",
                                       "VideoCommon::GpuWrittenList::NoteCpuOverwrite();"),
    # docs/draw-path-plan.md 11: the list pages leave the held-write mirror.
    "mirror-list-pages-not-told": ("                held_write_mirror->ListPages(*chunk.device, chunk.size);\n", "                (void)chunk;\n"),
    "mirror-list-pages-first-byte-only": ("held_write_mirror->ListPages(*chunk.device, chunk.size);", "held_write_mirror->ListPages(*chunk.device, 0);"),
    "mirror-list-pages-block-disabled": ("    if (held_write_mirror) {\n        for (const VideoCommon::GpuWrittenList::Chunk& chunk : chunks) {",
                                                 "    if (held_write_mirror && false) {\n        for (const VideoCommon::GpuWrittenList::Chunk& chunk : chunks) {"),
    # docs/gpu-produced-data-plan.md 15.59 (LW-1): the CPU-overwrite generation and the front's snapshot.
    "generation-not-bumped-on-cpu-write": ("        VideoCommon::GpuWrittenList::NoteCpuOverwriteNotice();\n        // CL-D5", "        // CL-D5"),
    "generation-not-bumped-on-invalidation": ("    if (gpu_written_lists && gpu_written_registry.CpuWriteOverListWords(device_addr, size)) {\n        VideoCommon::GpuWrittenList::NoteCpuOverwrite();\n    }\n    if (IsRegionGpuModified",
                                              "    if (IsRegionGpuModified"),
    "generation-not-bumped-on-retire-without-statistics": ("        if (gpu_written_registry.RetireCpuWrite(device_addr, size).removed) {\n            VideoCommon::GpuWrittenList::NoteCpuOverwrite();\n        }",
                                                           "        gpu_written_registry.RetireCpuWrite(device_addr, size);"),
    "generation-not-bumped-on-retire-with-statistics": ("    if (retired.removed) {\n        VideoCommon::GpuWrittenList::NoteCpuOverwrite();\n    }\n}", "}"),
    # docs/critical-path-study.md 10.135 B2-B2: the write synchronizations of a buffer operation follow the cache's field.
    "b2-should-sync-rereads-settings": ("        const bool should_sync = WriteSyncWaits(true);",
                                        "        const bool should_sync = Settings::IsGPUFenceBehaviorBalanced() || Settings::IsGPUFenceBehaviorAccurate();"),
    "b2-find-buffer-rereads-settings": ("            const bool should_sync = WriteSyncWaits(false);",
                                        "            const bool should_sync = Settings::IsGPUFenceBehaviorAccurate();"),
    "b2-write-sync-ignores-op": ("    if (buffer_op_no_gpu_wait) {\n        return false;\n    }\n    return Settings::",
                                 "    if (((void)buffer_op_no_gpu_wait, false)) {\n        return false;\n    }\n    return Settings::"),
    "b2-write-sync-balanced-dropped": ("(balanced_too && Settings::IsGPUFenceBehaviorBalanced())",
                                       "((void)balanced_too, false)"),
    # LW-2 left three DownloadMemory calls in the run lambda: the mutant returns before all of them.
    "snapshot-downloads-only-the-entry": ("    gpu_written_registry.ForEachListRun([&](u64 begin, u64 end) {\n        if (!any_served) {",
                                          "    gpu_written_registry.ForEachListRun([&](u64 begin, u64 end) {\n        if (true) {\n"
                                          "            (void)begin;\n            (void)end;\n            return;\n        }\n"
                                          "        if (!any_served) {"),
    # GR1-F1: WriteMemory must forget read traps before MarkRegionAsCpuModified uncaches pages.
    "gr1-write-memory-keeps-read-traps": ("    read_trapped_ranges.Forget(device_addr, size);\n    memory_tracker.MarkRegionAsCpuModified(device_addr, size);\n",
                                          "    memory_tracker.MarkRegionAsCpuModified(device_addr, size);\n"),
}
# retire-only-when-not-delegated also moves the call after the delegation (a second replacement).
EXTRA = {
    "retire-only-when-not-delegated": ("    }\n\n    tmp_buffer.resize_destructive(size);\n",
                                       "    }\n\n    NoteCpuWriteApplied(device_addr, size);\n    tmp_buffer.resize_destructive(size);\n"),
}

# 15.42 with 15.44 (CL-D19): the order of RasterizerVulkan::ReadGpuWrittenList, mutated in a copy of the real
# vk_rasterizer.cpp.
APPLY = "    gpu.InvalidateGPUCache();\n"
RASTERIZER_MUTATIONS = {
    "no-apply-before-download": (APPLY + "    if (apply_start", "    if (apply_start"),
    "apply-before-register": ("    u32 new_pages{};\n    {\n", "    gpu.InvalidateGPUCache();\n    u32 new_pages{};\n    {\n"),
    "apply-under-the-lock": ("    lock_timer.Acquired();\n    VideoCommon::GpuWrittenList::EntryRead read",
                             "    lock_timer.Acquired();\n    gpu.InvalidateGPUCache();\n    VideoCommon::GpuWrittenList::EntryRead read"),
    "apply-not-timed": ("VideoCommon::BackStats::Stamp() - apply_start);", "0 * apply_start);"),
    "new-pages-not-reported": ("read.new_list_pages = new_pages;", "read.new_list_pages = 0 * new_pages;"),
    # 15.59 (LW-1): RasterizerVulkan::TakeGpuWrittenListSnapshot keeps the order of the positive read.
    "snapshot-skips-held-writes": ("    gpu.InvalidateGPUCache();\n    if (apply_begin", "    if (apply_begin"),
    "snapshot-pages-not-registered": ("taken.new_list_pages = buffer_cache.RegisterGpuWrittenListPages(chunks);", "(void)chunks;"),
    # docs/critical-path-study.md 10.138 (B2a): the operation of a posted or staged buffer operation translating again
    # (the entry of before, or the device part on a new translation) instead of using the verified device ranges; each
    # keeps reading the verified range, so only the address changes.
    "b2a-clear-translates-again": ("return buffer_cache.DMAClearDevice(dest_range->address, amount, value);",
                                   "return buffer_cache.DMAClear(((void)dest_range->address, dest_address), amount, value);"),
    "b2a-copy-translates-again": ("buffer_cache.DMACopyDevice(source_range->address, dest_range->address, amount);",
                                  "buffer_cache.DMACopy(((void)source_range->address, src_address), "
                                  "((void)dest_range->address, dest_address), amount);"),
    "b2a-copy-source-translated-again": ("buffer_cache.DMACopyDevice(source_range->address, dest_range->address, amount);",
                                         "buffer_cache.DMACopyDevice(((void)source_range->address, "
                                         "*gpu_memory->GpuToCpuAddress(src_address)), dest_range->address, amount);"),
    "b2a-copy-destination-translated-again": ("buffer_cache.DMACopyDevice(source_range->address, dest_range->address, amount);",
                                              "buffer_cache.DMACopyDevice(source_range->address, ((void)dest_range->address, "
                                              "*gpu_memory->GpuToCpuAddress(dest_address)), amount);"),
}
# apply-before-register and apply-under-the-lock move the call: the original one goes.
RASTERIZER_EXTRA = {"apply-before-register": (APPLY + "    if (apply_start", "    if (apply_start"),
                    "apply-under-the-lock": (APPLY + "    if (apply_start", "    if (apply_start")}
RASTERIZER = ROOT / "src" / "video_core" / "renderer_vulkan" / "vk_rasterizer.cpp"

# BC3-B7 (docs/draw-path-plan.md 32.109): the two blocks extract_hooks.py copies out of texture_cache.h and maxwell_dma.cpp,
# mutated in copies of the real files (read with universal newlines: the extraction does not care about CRLF).
TEXTURE = ROOT / "src" / "video_core" / "texture_cache" / "texture_cache.h"
DMA = ROOT / "src" / "video_core" / "engines" / "maxwell_dma.cpp"
TEXTURE_NOTICE = "buffer_info.size,\n                                             note_guest_write);"
DMA_NOTICE = "VideoCommon::NoteMappedGuestWrite(memory_manager, regs.offset_out, size,"
SITE_MUTATIONS = {
    "keep-texture-download-commented": ("texture", TEXTURE_NOTICE,
                                        "buffer_info.size /* notice dropped */);"),
    "keep-texture-download-if-false": ("texture", TEXTURE_NOTICE,
                                       "buffer_info.size, [&](DAddr addr, u64 size) { "
                                       "if (false) note_guest_write(addr, size); });"),
    "keep-texture-download-wrong-extent": ("texture", TEXTURE_NOTICE,
                                           "buffer_info.size, [&](DAddr addr, u64 size) { "
                                           "note_guest_write(addr, size + 1); });"),
    "keep-texture-download-wrong-address": ("texture", TEXTURE_NOTICE,
                                            "buffer_info.size, [&](DAddr addr, u64 size) { "
                                            "note_guest_write(addr + 1, size); });"),
    "keep-remap-const-if-false": ("dma", "rasterizer->NoteDirectGuestWrite(addr, mapped_size);",
                                  "if (false) rasterizer->NoteDirectGuestWrite(addr, mapped_size);"),
    "keep-remap-const-call-if-false": ("dma", DMA_NOTICE, "if (false) " + DMA_NOTICE),
    "keep-remap-const-notes-components": ("dma", DMA_NOTICE, DMA_NOTICE.replace("size,", "regs.line_length_in,")),
    "keep-remap-const-wrong-address": ("dma", "rasterizer->NoteDirectGuestWrite(addr, mapped_size);",
                                       "rasterizer->NoteDirectGuestWrite(addr + 1, mapped_size);"),
    "keep-remap-const-only-bytes": ("dma", "if (!cleared_in_cache && size != 0) {", "(void)cleared_in_cache;\n            if (component_size == 1 && size != 0) {"),
    "keep-remap-const-ignores-clear-false": ("dma", "if (!cleared_in_cache && size != 0) {", "(void)cleared_in_cache;\n            if (component_size != 4 && size != 0) {"),
}

# docs/gpu-produced-data-plan.md 15.68 (LW-B1): the guest's recheck after a held answer of the mirror, mutated in a copy
# of the real header (put ahead of src/ on the include path). The memory orders are not mutated: one thread runs here,
# except the guest's read-modify-write (10.65.1 piece 2), which the two-thread litmus `[lw-b1-fence]` covers.
# Not clearing the answers is not a mutant: the next case's completion reads the destroyed mirror (a crash, not a kill).
MIRROR_H = "video_core/buffer_cache/held_write_mirror.h"
PAGES_H = "video_core/gpu_written_pages.h"
HEADER_MUTATIONS = {
    "held-answer-not-kept": (MIRROR_H, "        answers.mirror = this;\n        ++answers.count;\n", "        answers.mirror = this;\n"),
    "held-recheck-never-bumps": (MIRROR_H, "    if (HeldWriteMirror::CompleteHeldAnswers()) [[unlikely]] {\n        GpuWrittenList::NoteCpuOverwrite();\n",
                                 "    if (HeldWriteMirror::CompleteHeldAnswers()) [[unlikely]] {\n"),
    "held-recheck-always-bumps": (MIRROR_H, "bool listed_now = answers.count > HeldAnswers::Slots;", "bool listed_now = true;"),
    "held-recheck-reads-held-bits": (MIRROR_H, "answers.mirror->listed.AnySynchronized(", "answers.mirror->held.AnySynchronized("),
    "any-synchronized-inverted": (PAGES_H, "fetch_or(0, std::memory_order_acq_rel) & mask) != 0) {", "fetch_or(0, std::memory_order_acq_rel) & mask) == 0) {"),
    # 10.65.1 piece 2: the read-modify-write replaced by a relaxed load (the store buffering litmus `[lw-b1-fence]`).
    "held-recheck-relaxed-load": (PAGES_H, "fetch_or(0, std::memory_order_acq_rel) & mask) != 0) {", "load(std::memory_order_relaxed) & mask) != 0) {"),
}

OUT = Path(os.environ.get("GPU_WRITTEN_LISTS_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "gpu-written-lists-mutants")) / "hooks"


def replace_once(text, old, new, name):
    count = text.count(old)
    if count != 1:
        print(f"EXECUTOR ERROR: {name}: pattern found {count} times", file=sys.stderr)
        sys.exit(2)
    return text.replace(old, new)


def build_and_run(source_text, rasterizer_text, label, headers=None, sites=None):
    work = OUT / label
    work.mkdir(parents=True, exist_ok=True)
    for rel, text in (headers or {}).items():
        (work / rel).parent.mkdir(parents=True, exist_ok=True)
        (work / rel).write_text(text)
    cache = work / "buffer_cache.h"
    cache.write_text(source_text)
    rasterizer = work / "vk_rasterizer.cpp"
    rasterizer.write_text(rasterizer_text)
    texture = work / "texture_cache.h"
    texture.write_text(sites["texture"])
    dma = work / "maxwell_dma.cpp"
    dma.write_text(sites["dma"])
    inc = work / "cache_hooks_extracted.inc"
    subprocess.run([sys.executable, "-I", str(HERE / "extract_hooks.py"), str(cache), str(rasterizer), str(inc),
                    str(texture), str(dma)], check=True, stdout=subprocess.DEVNULL)
    binary = work / "hooks"
    build = subprocess.run([os.environ.get("CXX", "g++"), "-I", str(ROOT / "tools" / "list-diag-harness" / "stub"),
                            "-I", str(work), "-pthread", "-std=c++20", "-Wall", "-Wextra", "-Werror",
                            "-I", str(ROOT / "src"), "-O2", str(HERE / "cache_hooks.cpp"), "-lCatch2Main",
                            "-lCatch2", "-o", str(binary)], capture_output=True, text=True)
    if build.returncode != 0:
        print(f"EXECUTOR ERROR: {label}: build failed\n{build.stderr[-2000:]}", file=sys.stderr)
        sys.exit(2)
    run = subprocess.run([str(binary), TAG, "--reporter", "compact"], capture_output=True, text=True,
                         errors="replace")
    if run.returncode < 0:
        print(f"EXECUTOR ERROR: {label}: signal {-run.returncode}", file=sys.stderr)
        sys.exit(2)
    failed = sorted(set(re.findall(r"^.*?: failed: .*$", run.stdout, re.M)))
    if run.returncode != 0 and "failed:" not in run.stdout:
        print(f"EXECUTOR ERROR: {label}: exit {run.returncode} without a failed assertion\n{run.stdout[-2000:]}",
              file=sys.stderr)
        sys.exit(2)
    return run.returncode, failed


def main():
    argv = sys.argv[1:]
    unknown = set(argv) - set(MUTATIONS) - set(RASTERIZER_MUTATIONS) - set(HEADER_MUTATIONS) - set(SITE_MUTATIONS)
    if unknown:
        print(f"EXECUTOR ERROR: unknown mutation: {unknown}", file=sys.stderr)
        sys.exit(2)
    original = CACHE.read_text()
    original_rasterizer = RASTERIZER.read_text()
    original_sites = {"texture": TEXTURE.read_text(), "dma": DMA.read_text()}
    code, failed = build_and_run(original, original_rasterizer, "control", sites=original_sites)
    print(f"== control (no mutation): exit {code}, {len(failed)} failed assertions")
    if code != 0:
        print("EXECUTOR ERROR: the control fails", file=sys.stderr)
        sys.exit(2)
    survived = []
    for name in argv or list(MUTATIONS) + list(RASTERIZER_MUTATIONS) + list(HEADER_MUTATIONS) + list(SITE_MUTATIONS):
        text, rasterizer_text = original, original_rasterizer
        headers = {}
        sites = dict(original_sites)
        if name in SITE_MUTATIONS:
            key, old, new = SITE_MUTATIONS[name]
            sites[key] = replace_once(sites[key], old, new, name)
        elif name in HEADER_MUTATIONS:
            rel, old, new = HEADER_MUTATIONS[name]
            headers[rel] = replace_once((ROOT / "src" / rel).read_text(), old, new, name)
        elif name in MUTATIONS:
            text = replace_once(text, *MUTATIONS[name], name)
            if name in EXTRA:
                text = replace_once(text, *EXTRA[name], name)
        else:
            rasterizer_text = replace_once(rasterizer_text, *RASTERIZER_MUTATIONS[name], name)
            if name in RASTERIZER_EXTRA:
                rasterizer_text = replace_once(rasterizer_text, *RASTERIZER_EXTRA[name], name)
        code, failed = build_and_run(text, rasterizer_text, name, headers, sites)
        if code == 0:
            print(f"== {name}: SURVIVED")
            survived.append(name)
        else:
            print(f"== {name}: killed (Catch2 exit {code}; first failed assertions below)")
            for line in failed[:4]:
                print(f"   {line.split(': failed: ')[0]}")
    if survived:
        print(f"hooks mutants: {len(survived)} survived: {survived}", file=sys.stderr)
        sys.exit(1)
    print("hooks mutants: all killed")


if __name__ == "__main__":
    main()

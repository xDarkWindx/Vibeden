#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""BC3-B7 (docs/draw-path-plan.md 32.92 item 3, 32.104): the call sites of the guest write notice that the cloud cannot compile
(the texture cache's PopAsyncFlushes, the DMA engine's remap_const store, the rasterizer's NoteDirectGuestWrite). The
behavior behind them is tested in C++ (the helper in guest_write_notice.cpp, the buffer cache's writers in cache_hooks.cpp, the
fence manager's lambda in fence_manager_deferred.cpp); this checks, on the text of each function, that the call is there with
the arguments that name the range written. It is a structural check, not an execution: its self-test removes each call (and
changes each range) in a copy and requires the check to fail.

Usage: keep_sites.py [--self-test]   (reads the files of the repository; exit 1 on a missing call)"""
import re
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]

SITES = [
    # (file, start of the function, what its body must contain)
    ("src/video_core/texture_cache/texture_cache.h", "void TextureCache<P>::PopAsyncFlushes(NoteGuestWrite&& note_guest_write) {",
     ["VideoCommon::NoteMappedGuestWrite(*gpu_memory, buffer_info.address, buffer_info.size, note_guest_write);"]),
    ("src/video_core/engines/maxwell_dma.cpp", "void MaxwellDMA::Launch() {",
     ["VideoCommon::NoteMappedGuestWrite(memory_manager, regs.offset_out, size,",
      "rasterizer->NoteDirectGuestWrite(addr, mapped_size);"]),
    ("src/video_core/renderer_vulkan/vk_rasterizer.cpp", "void RasterizerVulkan::NoteDirectGuestWrite(DAddr addr, u64 size) {",
     ["buffer_cache.NoteGuestWrite(addr, size);"]),
]


def body_end(text, i):
    depth = 0
    while i < len(text):
        c = text[i]
        if text.startswith("//", i):
            i = text.index("\n", i)
            continue
        if text.startswith("/*", i):
            i = text.index("*/", i) + 2
            continue
        if c in "\"'":
            quote = c
            i += 1
            while text[i] != quote:
                i += 2 if text[i] == "\\" else 1
        elif c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return i
        i += 1
    raise SystemExit("keep_sites: unbalanced braces")


def check(root):
    problems = []
    for rel, start, needles in SITES:
        text = (root / rel).read_text()
        if text.count(start) != 1:
            problems.append(f"{rel}: '{start}' found {text.count(start)} times")
            continue
        begin = text.index(start)
        body = text[begin:body_end(text, text.index("{", begin)) + 1]
        for needle in needles:
            if needle not in body:
                problems.append(f"{rel}: the body of '{start}' no longer has: {needle}")
    return problems


def self_test():
    failures = []
    for rel, start, needles in SITES:
        for needle in needles:
            for label, replacement in (("removed", ""), ("changed range", needle.replace("(", "(0 + ", 1))):
                with tempfile.TemporaryDirectory() as tmp:
                    copy = Path(tmp)
                    for site_rel, _, _ in SITES:
                        target = copy / site_rel
                        target.parent.mkdir(parents=True, exist_ok=True)
                        target.write_text((ROOT / site_rel).read_text())
                    path = copy / rel
                    text = path.read_text()
                    if text.count(needle) != 1:
                        failures.append(f"{rel}: '{needle}' found {text.count(needle)} times (self-test)")
                        continue
                    path.write_text(text.replace(needle, replacement))
                    if not check(copy):
                        failures.append(f"{rel}: {label} '{needle}' went unnoticed")
    return failures


def main():
    problems = check(ROOT)
    if problems:
        print("\n".join("keep_sites: " + p for p in problems), file=sys.stderr)
        sys.exit(1)
    print(f"keep_sites: {sum(len(n) for _, _, n in SITES)} calls found in {len(SITES)} functions")
    if "--self-test" in sys.argv:
        failures = self_test()
        if failures:
            print("\n".join("keep_sites self-test: " + f for f in failures), file=sys.stderr)
            sys.exit(1)
        print("keep_sites self-test: every removal and every changed range is caught")


main()

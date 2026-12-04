#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""BC3-B7 (docs/draw-path-plan.md 32.92 item 3, 32.104): the call site of the guest write notice that the cloud cannot compile
nor extract (the rasterizer's NoteDirectGuestWrite). The texture cache's download and the DMA engine's remap_const store run
by their real blocks in cache_hooks.cpp since 32.109 (extract_hooks.py); the helper in guest_write_notice.cpp, the buffer
cache's writers in cache_hooks.cpp and the fence manager's lambda in fence_manager_deferred.cpp. This checks, on the text of
the function, that the call is there with the arguments that name the range written. It is a structural check, not an execution: its self-test removes each call (and
changes each range) in a copy and requires the check to fail.

Usage: keep_sites.py [--self-test]   (reads the files of the repository; exit 1 on a missing call)"""
import re
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]

SITES = [
    # (file, start of the function, list of (required text, expected count in body))
    ("src/video_core/renderer_vulkan/vk_rasterizer.cpp", "void RasterizerVulkan::NoteDirectGuestWrite(DAddr addr, u64 size) {",
     [("buffer_cache.NoteGuestWrite(addr, size);", 1)]),
    ("src/video_core/renderer_vulkan/vk_rasterizer.cpp", "void RasterizerVulkan::NoteQuietUniformWrite(DAddr addr, u64 size) {",
     [("buffer_cache.NoteQuietUniformWrite(addr, size);", 1),
      ("buffer_cache.NoteExternalUniformWrite(addr, size);", 1)]),
    ("src/video_core/renderer_vulkan/vk_rasterizer.cpp", "void RasterizerVulkan::InnerInvalidation(std::span<const std::pair<DAddr, std::size_t>> sequences) {",
     [("NoteQuietUniformWrite(addr, size);", 1)]),
    ("src/video_core/renderer_vulkan/vk_rasterizer.cpp", "bool RasterizerVulkan::QuietCommandWrite(DAddr addr, std::size_t size) {",
     [("NoteQuietUniformWrite(addr, size);", 2)]),
    ("src/video_core/renderer_vulkan/vk_rasterizer.cpp", "void RasterizerVulkan::AccelerateInlineToMemory(GPUVAddr address, size_t copy_size,",
     [("NoteQuietUniformWriteRange(address, *inline_device, copy_size);", 1),
      ("NoteQuietUniformWriteRange(address, *cpu_addr, copy_size);", 1)]),
    ("src/video_core/query_cache/query_cache.h", "bool QueryCacheBase<Traits>::SemiFlushQueryDirty(QueryCacheBase<Traits>::QueryLocation location) {",
     [("impl->rasterizer.BeginExternalUniformWrite();", 1),
      ("impl->rasterizer.NoteExternalUniformWrite(query_base->guest_address, sizeof(query_base->value));", 1),
      ("impl->rasterizer.NoteExternalUniformWrite(query_base->guest_address, sizeof(value_l));", 1)]),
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


def find_body_span(text, start):
    begin = text.index(start)
    end = body_end(text, text.index("{", begin)) + 1
    return begin, end


def replace_nth(text, needle, replacement, n):
    pos = -1
    for _ in range(n + 1):
        pos = text.index(needle, pos + 1)
    return text[:pos] + replacement + text[pos + len(needle):]


def check(root):
    problems = []
    for rel, start, needles in SITES:
        text = (root / rel).read_text()
        if text.count(start) != 1:
            problems.append(f"{rel}: '{start}' found {text.count(start)} times")
            continue
        begin, end = find_body_span(text, start)
        body = text[begin:end]
        for needle, expected in needles:
            found = body.count(needle)
            if found != expected:
                problems.append(f"{rel}: the body of '{start}' has '{needle}' {found} time(s), expected {expected}")
    return problems


def self_test():
    failures = []
    unique_files = sorted({rel for rel, _, _ in SITES})
    for rel, start, needles in SITES:
        for needle, expected in needles:
            for occurrence in range(expected):
                for label, replacement in (("removed", ""), ("changed range", needle.replace("(", "(0 + ", 1))):
                    with tempfile.TemporaryDirectory() as tmp:
                        copy = Path(tmp)
                        for site_rel in unique_files:
                            target = copy / site_rel
                            target.parent.mkdir(parents=True, exist_ok=True)
                            target.write_text((ROOT / site_rel).read_text())
                        path = copy / rel
                        text = path.read_text()
                        begin, end = find_body_span(text, start)
                        body = text[begin:end]
                        if body.count(needle) != expected:
                            failures.append(f"{rel}: '{needle}' in '{start}' found {body.count(needle)} times (self-test)")
                            continue
                        mutated_body = replace_nth(body, needle, replacement, occurrence)
                        path.write_text(text[:begin] + mutated_body + text[end:])
                        if not check(copy):
                            failures.append(f"{rel}: {label} occurrence {occurrence} of '{needle}' in '{start}' went unnoticed")
    return failures


def main():
    problems = check(ROOT)
    if problems:
        print("\n".join("keep_sites: " + p for p in problems), file=sys.stderr)
        sys.exit(1)
    total_calls = sum(expected for _, _, needles in SITES for _, expected in needles)
    print(f"keep_sites: {total_calls} calls found in {len(SITES)} functions")
    if "--self-test" in sys.argv:
        failures = self_test()
        if failures:
            print("\n".join("keep_sites self-test: " + f for f in failures), file=sys.stderr)
            sys.exit(1)
        print("keep_sites self-test: every removal and every changed range is caught")


main()

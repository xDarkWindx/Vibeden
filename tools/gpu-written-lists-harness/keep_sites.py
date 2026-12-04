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
     [("NoteQuietUniformWrite(inline_device, copy_size);", 1),
      ("NoteQuietUniformWrite(seg_device, seg_size);", 1)]),
    ("src/video_core/query_cache/query_cache.h", "bool QueryCacheBase<Traits>::SemiFlushQueryDirty(QueryCacheBase<Traits>::QueryLocation location) {",
     [("impl->rasterizer.BeginExternalUniformWrite();", 1),
      ("impl->rasterizer.NoteExternalUniformWrite(guest_address, sizeof(value_l));", 1),
      ("Tegra::Engines::AcquireAnswer::PublishLandedReport(guest_address, value_l, false);", 1),
      ("QueryPublication::TrySemiFlushReport(*query_base, write_short);", 1)]),
    ("src/video_core/engines/kepler_compute.cpp", "auto add_release = [this, address, payload, target] {",
     [("VideoCommon::NoteUnboundWordWriteChecked(", 1),
      ("rasterizer->NoteExternalUniformWrite(device, sizeof(u32));", 1),
      ("AA::PublishLanded(device, value);", 1),
      ("rasterizer->NoteExternalUniformEpoch();", 1)]),
]

KEPLER_REL = "src/video_core/engines/kepler_compute.cpp"
KEPLER_START = "auto add_release = [this, address, payload, target] {"
KEPLER_HELPER = "VideoCommon::NoteUnboundWordWriteChecked("


def skip_trivia(text, i):
    c = text[i]
    if text.startswith("//", i):
        nl = text.find("\n", i)
        return len(text) if nl == -1 else nl + 1
    if text.startswith("/*", i):
        return text.index("*/", i) + 2
    if c in "\"'":
        quote = c
        i += 1
        while text[i] != quote:
            i += 2 if text[i] == "\\" else 1
        return i + 1
    return i


def matching_end(text, i, opener, closer):
    depth = 0
    while i < len(text):
        nxt = skip_trivia(text, i)
        if nxt != i:
            i = nxt
            continue
        c = text[i]
        if c == opener:
            depth += 1
        elif c == closer:
            depth -= 1
            if depth == 0:
                return i
        i += 1
    raise SystemExit(f"keep_sites: unbalanced {opener}{closer}")


def body_end(text, i):
    return matching_end(text, i, "{", "}")


def split_top_level_args(args_text):
    args = []
    start = 0
    paren = brace = bracket = 0
    i = 0
    while i < len(args_text):
        nxt = skip_trivia(args_text, i)
        if nxt != i:
            i = nxt
            continue
        c = args_text[i]
        if c == "(":
            paren += 1
        elif c == ")":
            paren -= 1
        elif c == "{":
            brace += 1
        elif c == "}":
            brace -= 1
        elif c == "[":
            bracket += 1
        elif c == "]":
            bracket -= 1
        elif c == "," and paren == 0 and brace == 0 and bracket == 0:
            args.append(args_text[start:i])
            start = i + 1
        i += 1
    args.append(args_text[start:])
    return args


def find_body_span(text, start):
    begin = text.index(start)
    end = body_end(text, text.index("{", begin)) + 1
    return begin, end


def replace_nth(text, needle, replacement, n):
    pos = -1
    for _ in range(n + 1):
        pos = text.index(needle, pos + 1)
    return text[:pos] + replacement + text[pos + len(needle):]


def check_kepler_unbound_add_release(root):
    problems = []
    text = (root / KEPLER_REL).read_text()
    if text.count(KEPLER_START) != 1:
        return problems  # already reported by SITES loop
    begin, end = find_body_span(text, KEPLER_START)
    body = text[begin:end]
    if "GpuToCpuAddress(address, sizeof(u32))" in body or re.search(r"GpuToCpuAddress\s*\([^,)]*,", body):
        problems.append(f"{KEPLER_REL}: '{KEPLER_START}' must not call the 2-arg GpuToCpuAddress overload")
    if "return;" not in body:
        problems.append(f"{KEPLER_REL}: '{KEPLER_START}' missing bound-branch return")
        return problems
    unbound = body[body.index("return;") + len("return;"):]
    if unbound.count(KEPLER_HELPER) != 1:
        problems.append(
            f"{KEPLER_REL}: unbound branch of '{KEPLER_START}' has '{KEPLER_HELPER}' {unbound.count(KEPLER_HELPER)} time(s), expected 1"
        )
        return problems
    call_open = unbound.index("(", unbound.index(KEPLER_HELPER))
    call_close = matching_end(unbound, call_open, "(", ")")
    args = split_top_level_args(unbound[call_open + 1:call_close])
    if len(args) != 6:
        problems.append(f"{KEPLER_REL}: NoteUnboundWordWriteChecked expected 6 arguments, found {len(args)}")
        return problems
    for idx, expected_arg in enumerate(("memory_manager", "address", "sizeof(u32)")):
        if args[idx].strip() != expected_arg:
            problems.append(
                f"{KEPLER_REL}: NoteUnboundWordWriteChecked arg {idx} is '{args[idx].strip()}', expected '{expected_arg}'"
            )
    publish_arg = args[4]
    fallback_arg = args[5]
    for needle in ("rasterizer->NoteExternalUniformWrite(device, sizeof(u32));", "AA::PublishLanded(device, value);"):
        if publish_arg.count(needle) != 1:
            problems.append(
                f"{KEPLER_REL}: NoteUnboundWordWriteChecked publish callback has '{needle}' {publish_arg.count(needle)} time(s), expected 1"
            )
    fallback_needle = "rasterizer->NoteExternalUniformEpoch();"
    if fallback_arg.count(fallback_needle) != 1:
        problems.append(
            f"{KEPLER_REL}: NoteUnboundWordWriteChecked fallback callback has '{fallback_needle}' {fallback_arg.count(fallback_needle)} time(s), expected 1"
        )
    return problems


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
    problems.extend(check_kepler_unbound_add_release(root))
    return problems


def copy_site_files(copy, unique_files):
    for site_rel in unique_files:
        target = copy / site_rel
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text((ROOT / site_rel).read_text())


def self_test():
    failures = []
    unique_files = sorted({rel for rel, _, _ in SITES})
    for rel, start, needles in SITES:
        for needle, expected in needles:
            for occurrence in range(expected):
                for label, replacement in (("removed", ""), ("changed range", needle.replace("(", "(0 + ", 1))):
                    with tempfile.TemporaryDirectory() as tmp:
                        copy = Path(tmp)
                        copy_site_files(copy, unique_files)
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

    # UB2-A targeted self-tests: reverting to 2-arg GpuToCpuAddress, sneaking in a 2-arg call, or moving callbacks out.
    kepler_text = (ROOT / KEPLER_REL).read_text()
    k_begin, k_end = find_body_span(kepler_text, KEPLER_START)
    k_body = kepler_text[k_begin:k_end]
    helper_pos = k_body.index(KEPLER_HELPER)
    helper_close = matching_end(k_body, k_body.index("(", helper_pos), "(", ")")
    helper_stmt_end = k_body.index(";", helper_close) + 1
    helper_stmt = k_body[helper_pos:helper_stmt_end]

    reverted_body = (
        k_body[:helper_pos]
        + "const auto device_opt = memory_manager.GpuToCpuAddress(address, sizeof(u32));\n"
        + "if (device_opt) {\n"
        + "    const DAddr device = *device_opt;\n"
        + "    rasterizer->NoteExternalUniformWrite(device, sizeof(u32));\n"
        + "    AA::PublishLanded(device, value);\n"
        + "} else {\n"
        + "    rasterizer->NoteExternalUniformEpoch();\n"
        + "}"
        + k_body[helper_stmt_end:]
    )
    two_arg_injected = (
        k_body[:helper_pos]
        + "(void)memory_manager.GpuToCpuAddress(address, sizeof(u32));\n"
        + k_body[helper_pos:]
    )
    publish_moved = (
        k_body[:helper_pos]
        + helper_stmt.replace("AA::PublishLanded(device, value);", "")
        + "\nAA::PublishLanded(device, value);"
        + k_body[helper_stmt_end:]
    )
    fallback_moved = (
        k_body[:helper_pos]
        + helper_stmt.replace("rasterizer->NoteExternalUniformEpoch();", "")
        + "\nrasterizer->NoteExternalUniformEpoch();"
        + k_body[helper_stmt_end:]
    )
    for label, mutated_body in (
        ("reverted to 2-arg GpuToCpuAddress", reverted_body),
        ("injected 2-arg GpuToCpuAddress", two_arg_injected),
        ("moved PublishLanded outside publish callback", publish_moved),
        ("moved NoteExternalUniformEpoch outside fallback callback", fallback_moved),
    ):
        with tempfile.TemporaryDirectory() as tmp:
            copy = Path(tmp)
            copy_site_files(copy, unique_files)
            path = copy / KEPLER_REL
            path.write_text(kepler_text[:k_begin] + mutated_body + kepler_text[k_end:])
            if not check(copy):
                failures.append(f"{KEPLER_REL}: {label} went unnoticed")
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
        print("keep_sites self-test: every removal, changed range, and UB2-A regression is caught")


main()

#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Copies, unchanged, the CPU write hooks of the buffer cache out of buffer_cache.h (docs/gpu-produced-data-plan.md 15.36
with 15.38): WriteMemory, CachedWriteMemory, OnCPUWrite and NoteCpuWriteApplied; and the positive read (15.42 with 15.44):
BufferCache's RegisterGpuWrittenListPages and ReadGpuWrittenList, and RasterizerVulkan::ReadGpuWrittenList out of
vk_rasterizer.cpp (the order: register, apply the held CPU writes, download and compose); and the front's snapshot (15.59):
BufferCache's SnapshotGpuWrittenLists and RasterizerVulkan::TakeGpuWrittenListSnapshot. Only the qualification changes
(`template <class P>` and `BufferCache<P>::` become `HookCache::`, `RasterizerVulkan::` becomes `HookRasterizer::`), so
that cache_hooks.cpp compiles the real bodies as members of stand-ins. The brace matching skips string and character
literals and comments.

docs/critical-path-study.md 10.135 B2-B2: FindBuffer, SynchronizeBufferWrites and WriteSyncWaits too, so that the write
synchronizations DMACopy and DMAClear reach are the real ones. 10.138 (B2a): DMAClearDevice and DMACopyDevice, the operation
on device addresses that DMAClear and DMACopy call after translating.

BC3-B7 (docs/draw-path-plan.md 32.109): two blocks the cloud cannot compile inside their own function, copied unchanged next
to out.inc for cache_hooks.cpp to run in stand-ins: the buffer branch of the asynchronous download of
TextureCache<P>::PopAsyncFlushes (texture_download_branch.inc: the `else` block of `if (download_info.is_swizzle)`) and the
remap_const store of MaxwellDMA::Launch (remap_const_branch.inc: from `auto& accelerate` to the end of the remap block).

docs/critical-path-study.md 10.138 (B2a): the operation a posted or staged buffer operation runs, the `run` lambda of
RasterizerVulkan::TryPostedBufferOp (before IU1: AccelerateBufferOp; buffer_op_run.inc: the statement, from `const auto run = [&] {` to its `};`), so
that the case of the remap after the last check runs the real call with the verified device ranges.

Usage: extract_hooks.py <buffer_cache.h> <vk_rasterizer.cpp> <out.inc> <texture_cache.h> <maxwell_dma.cpp>"""
import re
import sys
from pathlib import Path

NAMES = ['WriteMemory', 'CachedWriteMemory', 'OnCPUWrite', 'NoteCpuWriteApplied', 'RegisterGpuWrittenListPages',
         'ReadGpuWrittenList', 'SnapshotGpuWrittenLists', 'InlineMemory', 'DMAClear', 'DMACopy', 'DMAClearDevice',
         'DMACopyDevice', 'FindBuffer', 'SynchronizeBufferWrites', 'WriteSyncWaits']
# BC3-B7 (docs/draw-path-plan.md 32.104): the writers that tell the uniform keep table about a guest write the CPU dirty bits
# never saw (NoteGuestWrite); the overload with three arguments of DownloadBufferMemory (the other one calls it).
EXTRA = [('DownloadBufferMemory', r'Buffer& buffer, DAddr device_addr, u64 size\)')]
RASTERIZER_NAMES = ['ReadGpuWrittenList', 'TakeGpuWrittenListSnapshot']


def body_end(text, i):
    """Index of the brace closing the one at `i`."""
    depth = 0
    n = len(text)
    while i < n:
        c = text[i]
        if text.startswith('//', i):
            i = text.index('\n', i)
            continue
        if text.startswith('/*', i):
            i = text.index('*/', i) + 2
            continue
        if c in '"\'':
            quote = c
            i += 1
            while text[i] != quote:
                i += 2 if text[i] == '\\' else 1
            i += 1
            continue
        if c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                return i
        i += 1
    raise SystemExit('extract_hooks: unbalanced braces')


def function_body(text, start, label):
    """The text of the function whose definition begins with `start` (found exactly once), braces included."""
    if text.count(start) != 1:
        raise SystemExit(f'extract_hooks: {label}: "{start}" found {text.count(start)} times, expected 1')
    begin = text.index(start)
    open_brace = text.index('{', begin + len(start) - 1)
    return text[open_brace:body_end(text, open_brace) + 1]


def unique(text, needle, label):
    if text.count(needle) != 1:
        raise SystemExit(f'extract_hooks: {label}: "{needle}" found {text.count(needle)} times, expected 1')
    return text.index(needle)


def texture_download_branch(texture):
    body = function_body(texture, 'void TextureCache<P>::PopAsyncFlushes(NoteGuestWrite&& note_guest_write, Fallback&& fallback) {',
                         'PopAsyncFlushes')
    start = unique(body, 'if constexpr (IMPLEMENTS_ASYNC_DOWNLOADS) {', 'PopAsyncFlushes')
    async_open = body.index('{', start)
    asynchronous = body[async_open:body_end(body, async_open) + 1]
    swizzle = unique(asynchronous, 'if (download_info.is_swizzle) {', 'PopAsyncFlushes, asynchronous branch')
    swizzle_close = body_end(asynchronous, asynchronous.index('{', swizzle))
    match = re.match(r'\s*else\s*\{', asynchronous[swizzle_close + 1:])
    if not match:
        raise SystemExit('extract_hooks: PopAsyncFlushes: no else after the swizzle branch')
    else_open = swizzle_close + match.end()
    return asynchronous[else_open:body_end(asynchronous, else_open) + 1]


def remap_const_branch(dma):
    body = function_body(dma, 'void MaxwellDMA::Launch() {', 'MaxwellDMA::Launch')
    start = unique(body, 'auto& accelerate = rasterizer->AccessAccelerateDMA();', 'MaxwellDMA::Launch')
    remap = unique(body, 'if (regs.launch_dma.remap_enable != 0 && is_const_a_dst) {', 'MaxwellDMA::Launch')
    if remap < start:
        raise SystemExit('extract_hooks: MaxwellDMA::Launch: the remap block comes before the accelerate')
    return body[start:body_end(body, body.index('{', remap)) + 1]


def buffer_op_run(rasterizer):
    # IU1 (1e6352aa) moved the core of AccelerateBufferOp into TryPostedBufferOp (it returns std::optional<bool>); the run
    # lambda moved with it and now starts with the inline-upload branch (`run_inline`, which the site stands in for).
    body = function_body(rasterizer, 'std::optional<bool> RasterizerVulkan::TryPostedBufferOp(', 'TryPostedBufferOp')
    start = unique(body, 'const auto run = [&] {', 'TryPostedBufferOp')
    close = body_end(body, body.index('{', start))
    if body[close + 1] != ';':
        raise SystemExit('extract_hooks: TryPostedBufferOp: the run lambda does not end its statement')
    return body[start:close + 2]


def main():
    source = Path(sys.argv[1]).read_text()
    rasterizer = Path(sys.argv[2]).read_text()
    out = Path(sys.argv[3])
    chunks = []
    for name in NAMES:
        pattern = r'template <class P>\n([^\n]*?)BufferCache<P>::' + name + r'\('
        found = list(re.finditer(pattern, source))
        if len(found) != 1:
            raise SystemExit(f'extract_hooks: BufferCache<P>::{name} found {len(found)} times, expected 1')
        match = found[0]
        end = body_end(source, source.index('{', match.end()))
        text = source[match.start():end + 1]
        text = text.replace('template <class P>\n', '', 1).replace('BufferCache<P>::', 'HookCache::', 1)
        chunks.append(f'// ---- extracted unchanged from buffer_cache.h: BufferCache<P>::{name}\n{text}\n\n')
    for name, signature in EXTRA:
        found = list(re.finditer(r'template <class P>\n([^\n]*?)BufferCache<P>::' + name + r'\(' + signature, source))
        if len(found) != 1:
            raise SystemExit(f'extract_hooks: BufferCache<P>::{name}({signature}) found {len(found)} times, expected 1')
        match = found[0]
        end = body_end(source, source.index('{', match.end()))
        text = source[match.start():end + 1]
        text = text.replace('template <class P>\n', '', 1).replace('BufferCache<P>::', 'HookCache::', 1)
        chunks.append(f'// ---- extracted unchanged from buffer_cache.h: BufferCache<P>::{name}\n{text}\n\n')
        # The same body again as a member of the stand-in without memory maps (USE_MEMORY_MAPS is the platform's constant:
        # one body, two branches, and each branch notes its own writes).
        chunks.append(f'// ---- the same, for the immediate download (no memory maps)\n{text.replace("HookCache::", "HookCacheImmediate::", 1)}\n\n')
    for name in RASTERIZER_NAMES:
        found = list(re.finditer(r'\n([^\n]*?)RasterizerVulkan::' + name + r'\(', rasterizer))
        if len(found) != 1:
            raise SystemExit(f'extract_hooks: RasterizerVulkan::{name} found {len(found)} times, expected 1')
        match = found[0]
        end = body_end(rasterizer, rasterizer.index('{', match.end()))
        text = rasterizer[match.start() + 1:end + 1].replace('RasterizerVulkan::', 'HookRasterizer::', 1)
        chunks.append(f'// ---- extracted unchanged from vk_rasterizer.cpp: RasterizerVulkan::{name}\n{text}\n\n')
    out.write_text(''.join(chunks))
    texture = Path(sys.argv[4]).read_text()
    dma = Path(sys.argv[5]).read_text()
    (out.parent / 'texture_download_branch.inc').write_text(
        '// ---- extracted unchanged from texture_cache.h: the buffer branch of PopAsyncFlushes\n'
        + texture_download_branch(texture) + '\n')
    (out.parent / 'remap_const_branch.inc').write_text(
        '// ---- extracted unchanged from maxwell_dma.cpp: the remap_const store of Launch\n'
        + remap_const_branch(dma) + '\n')
    (out.parent / 'buffer_op_run.inc').write_text(
        '// ---- extracted unchanged from vk_rasterizer.cpp: the run lambda of TryPostedBufferOp\n'
        + buffer_op_run(rasterizer) + '\n')
    print(f'extract_hooks: {len(chunks)} functions and 3 blocks')


main()

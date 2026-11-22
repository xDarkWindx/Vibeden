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

Usage: extract_hooks.py <buffer_cache.h> <vk_rasterizer.cpp> <out.inc>"""
import re
import sys
from pathlib import Path

NAMES = ['WriteMemory', 'CachedWriteMemory', 'OnCPUWrite', 'NoteCpuWriteApplied', 'RegisterGpuWrittenListPages',
         'ReadGpuWrittenList', 'SnapshotGpuWrittenLists', 'InlineMemory', 'DMAClear', 'DMACopy']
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
    print(f'extract_hooks: {len(chunks)} functions')


main()

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Copies, unchanged, the reuse logic of the Vulkan staging pool out of vk_staging_buffer_pool.cpp:
Request, FreeDeferred, GetStagingBuffer, TryGetReservedBuffer, GetCache and ReleaseLevel (the sweep, with the idle
upload buffers it keeps since docs/speed-round.md V3.1 item 3). The harness compiles them
against substitutes for the device, the allocator and the scheduler's tick clock (pool.cpp)."""
import re
import sys
from pathlib import Path

source = Path(sys.argv[1]).read_text()
out = Path(sys.argv[2])
NAMES = ['Request', 'FreeDeferred', 'GetStagingBuffer', 'TryGetReservedBuffer', 'GetCache', 'ReleaseLevel']
chunks = []
for name in NAMES:
    found = list(re.finditer(r'StagingBufferPool::' + name + r'\(', source))
    if len(found) != 1:
        raise SystemExit(f'extract: StagingBufferPool::{name} found {len(found)} times, expected 1')
    match = found[0]
    # The return type may sit on the line before (std::optional<...>, StagingBuffersCache&).
    start = source.rfind('\n', 0, match.start()) + 1
    previous = source.rfind('\n', 0, start - 1) + 1
    if not source[previous:start].strip().endswith(('}', ';')) and source[previous:start].strip():
        start = previous
    depth, i = 0, source.index('{', match.end())
    while True:
        if source[i] == '{':
            depth += 1
        elif source[i] == '}':
            depth -= 1
            if depth == 0:
                break
        i += 1
    chunks.append(f'// ---- extracted unchanged: StagingBufferPool::{name}\n' + source[start:i + 1] + '\n')
out.write_text(''.join(chunks))
print(f'extract: {len(chunks)} functions')

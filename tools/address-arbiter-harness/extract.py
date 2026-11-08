#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compile only the unmodified register transport bodies, never the kernel TU in cloud."""
from pathlib import Path
import sys
root = Path(__file__).resolve().parents[2]
s = (root / 'src/core/hle/kernel/svc.cpp').read_text()
helpers = s[s.index('static uint32_t GetArg32'):s.index('static_assert(sizeof(ArbitrationType)')]
blocks = []
for suffix in ['64', '64From32']:
    start = s.index(f'static void SvcWrap_WaitForAddress{suffix}(')
    end = s.index('\n}', start) + 2
    blocks.append(s[start:end])
Path(sys.argv[1]).write_text('#include <array>\n#include <cstring>\n#include <span>\n#include <type_traits>\nnamespace Kernel::Svc {\n' + helpers + '\n'.join(blocks) + '\n}\n')

# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of the pure part of the native storage experiment ceilings (docs/gpu-contract-inventory.md 7.9.11,
E1-C) on the shared assertion-only executor: storage_buffer_size.h is mutated on a copy and the [storage-ranges] cases
of native_shader.cpp run against it. Goes away with the keys, after the A/B of that section.

Usage: python3 storage_caps_mutants.py [mutation-name...]   (builds the IR objects through ir_suite.sh first)"""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/common'))
import header_mutants  # noqa: E402
IR = Path(os.environ.get('NATIVE_IR_OUT', Path(os.environ.get('TMPDIR', '/tmp')) / 'native-ir'))
OUT = Path(os.environ.get('NATIVE_STORAGE_CAPS_MUTANTS_OUT', Path(os.environ.get('TMPDIR', '/tmp')) / 'native-storage-caps-mutants'))
HEADER_REL = 'video_core/buffer_cache/storage_buffer_size.h'

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    'cap-ignored': ('return cap != 0 ? (std::min)(wanted, cap) : wanted;', 'return wanted + 0 * cap;'),
    'cap-grows-the-binding': ('return cap != 0 ? (std::min)(wanted, cap) : wanted;', 'return cap != 0 ? cap : wanted;'),
    'cap-sides-swapped': ('const u64 cap = is_written ? caps.written_bytes : caps.read_bytes;',
                          'const u64 cap = is_written ? caps.read_bytes : caps.written_bytes;'),
    'parse-accepts-zero': ('if (!valid || value < 1 || value > 4095) {', 'if (!valid || value > 4095) {'),
    'parse-accepts-4096': ('if (!valid || value < 1 || value > 4095) {', 'if (!valid || value < 1 || value > 4096) {'),
    'parse-accepts-letters': ("valid = valid && digit >= '0' && digit <= '9';", "valid = valid && digit >= '0';"),
    'parse-accepts-long-text': ('bool valid = !text.empty() && text.size() <= 4;', 'bool valid = !text.empty();'),
    'parse-accepts-empty': ('bool valid = !text.empty() && text.size() <= 4;', 'bool valid = text.size() <= 4; if (text.empty()) return 0;'),
    'parse-unit-dropped': ('return value << 20;', 'return value;'),
    'read-key-fills-written': ('caps.read_bytes = ParseNativeStorageCapMiB(', 'caps.written_bytes = ParseNativeStorageCapMiB('),
    # Windows of 7.9.19.
    'window-forgets-the-prefix': ('return (std::min)(binding_size, prefix + window);', 'return (std::min)(binding_size, window);'),
    'window-exceeds-the-binding': ('return (std::min)(binding_size, prefix + window);', 'return prefix + window;'),
    'window-zero-is-empty': ('    if (window == 0) {\n        return binding_size;', '    if (window == 0) {\n        return 0;'),
    'mark-window-off-by-default': ('u64 mark_window_bytes{8 * 1024 * 1024};', 'u64 mark_window_bytes{};'),
    'sync-window-off-by-default': ('u64 sync_window_bytes{8 * 1024 * 1024};', 'u64 sync_window_bytes{};'),
    'window-keys-swapped': ('caps.mark_window_bytes = ParseNativeStorageWindowMiB(', 'caps.sync_window_bytes = ParseNativeStorageWindowMiB('),
    'window-zero-refused': ('return text == "0" ? u64{0} : ParseNativeStorageCapMiB(name, text);', 'return ParseNativeStorageCapMiB(name, text);'),
    'far-sync-on-every-use': ('        if (tick == now && from >= begin && to <= end) {\n            return false;', '        if (false) {\n            return false;'),
    'far-sync-forgets-the-frame': ('        if (tick == now && from >= begin && to <= end) {', '        if (from >= begin && to <= end) {'),
    'far-sync-covers-the-gap': ('const bool joins = tick == now && from <= end && to >= begin;', 'const bool joins = tick == now;'),
    'far-sync-empty-range-claimed': ('        if (from >= to) {\n            return false;', '        if (from > to) {\n            return false;'),
    # Inventory 7.9.25 (7.9-B4): PlanNativeStorageUse, the decision both BindHost*StorageBuffers share.
    'use-mark-is-bound-size': ('use.mark = mark_size != 0 ? (std::min)(mark_size, size) : size;', 'use.mark = size;'),
    'use-mark-zero-is-empty': ('use.mark = mark_size != 0 ? (std::min)(mark_size, size) : size;', 'use.mark = mark_size != 0 ? (std::min)(mark_size, size) : 0;'),
    'use-mark-grows-the-binding': ('use.mark = mark_size != 0 ? (std::min)(mark_size, size) : size;', 'use.mark = mark_size != 0 ? mark_size : size;'),
    'use-usage-shrinks-with-sync-window': ('use.used = size;', 'use.used = sync_size != 0 ? (std::min)(sync_size, size) : size;'),
    'use-usage-with-mark': ('use.used = size;', 'use.used = use.mark;'),
    'use-rest-every-use': ('if (use.sync_now != size && far_sync.Claim(frame_tick, offset + use.sync_now, offset + size)) {',
                           'if (use.sync_now != size && (far_sync.Claim(frame_tick, offset + use.sync_now, offset + size) || true)) {'),
    'use-rest-never': ('if (use.sync_now != size && far_sync.Claim(', 'if (false && far_sync.Claim('),
    'use-rest-claims-from-start': ('far_sync.Claim(frame_tick, offset + use.sync_now, offset + size)', 'far_sync.Claim(frame_tick, offset, offset + size)'),
    'use-rest-size-is-whole': ('use.sync_rest_size = size - use.sync_now;', 'use.sync_rest_size = size;'),
    'use-sync-zero-is-empty': ('use.sync_now = sync_size != 0 ? (std::min)(sync_size, size) : size;', 'use.sync_now = sync_size != 0 ? (std::min)(sync_size, size) : 0;'),
    'use-sync-window-ignored': ('use.sync_now = sync_size != 0 ? (std::min)(sync_size, size) : size;', 'use.sync_now = size;'),
    'use-tick-ignored': ('far_sync.Claim(frame_tick, offset + use.sync_now', 'far_sync.Claim(0, offset + use.sync_now'),
    # Inventory 7.9.26: PlanNativeStorageMark, the experiment key and the limiter of the translation log.
    'mark-extent-without-prefix': ('reach.bytes < room ? prefix + reach.bytes : binding_size', 'reach.bytes < room ? reach.bytes : binding_size'),
    'mark-extent-without-min': ('reach.bytes < room ? prefix + reach.bytes : binding_size', '(reach.bytes < room || true) ? prefix + reach.bytes : binding_size'),
    'mark-extent-key-ignored': ('if (caps.mark_by_extent && reach.state == NativeWriteReach::State::Resolved) {', 'if (reach.state == NativeWriteReach::State::Resolved) {'),
    'mark-extent-unresolved-taken': ('if (caps.mark_by_extent && reach.state == NativeWriteReach::State::Resolved) {',
                                     'if (caps.mark_by_extent && reach.state >= NativeWriteReach::State::Unresolved) {'),
    'mark-extent-ignores-window-key': ('return {.size = NativeStorageWindow(binding_size, prefix, caps.mark_window_bytes), .by_extent = false};',
                                       'return {.size = NativeStorageWindow(binding_size, prefix, 8 * 1024 * 1024), .by_extent = false};'),
    'mark-extent-flag-always': ('caps.mark_window_bytes), .by_extent = false};', 'caps.mark_window_bytes), .by_extent = true};'),
    'mark-extent-off-by-default': ('bool mark_by_extent{true};', 'bool mark_by_extent{};'),
    'mark-extent-key-accepts-anything': ('if (text != "0" && text != "1") {', 'if (false) {'),
    'mark-extent-key-inverted': ('return text == "1";', 'return text == "0";'),
    'mark-extent-key-not-read': ('caps.mark_by_extent = ParseNativeStorageSwitch(NATIVE_STORAGE_MARK_EXTENT_NAME, mark_extent_text);', '(void)mark_extent_text;'),
    'unproven-log-budget-16': ('return total <= 512 || total % 1024 == 0;', 'return total <= 16 || total % 1024 == 0;'),
    'unproven-log-never-again': ('return total <= 512 || total % 1024 == 0;', 'return total <= 512;'),
    'unproven-log-unlimited': ('        if (ShouldLogNativeStorageUnproven(total)) {', '        if (true) {'),
    'unproven-counts-reads': ('        if (!descriptor.is_written) {\n            continue;\n        }', ''),
    'unproven-logs-proven': ('native_storage_extent_proven.fetch_add(1, std::memory_order_relaxed);\n            continue;', 'native_storage_extent_proven.fetch_add(1, std::memory_order_relaxed);'),
    'unproven-proven-total-dropped': ('native_storage_extent_proven.fetch_add(1, std::memory_order_relaxed);', '(void)0;'),
}

if __name__ == '__main__':
    build = subprocess.run(['sh', str(ROOT / 'tools/native-shader-harness/ir_suite.sh')], env={**os.environ, 'NATIVE_IR_BUILD_ONLY': '1'})
    if build.returncode:
        print('EXECUTOR ERROR: the IR objects do not build; no mutation result is valid', file=sys.stderr)
        raise SystemExit(2)
    objects = sorted(str(p) for p in (IR / 'obj').glob('*.o'))
    if not objects:
        print('EXECUTOR ERROR: no IR objects after the build', file=sys.stderr)
        raise SystemExit(2)
    raise SystemExit(header_mutants.main(
        ROOT, ROOT / 'src' / HEADER_REL, HEADER_REL, ROOT / 'src/tests/video_core/native_shader.cpp', '[storage-ranges]',
        MUTATIONS, OUT, 'native storage ceilings mutants', sys.argv[1:], warnings=['-w', '-DFMT_HEADER_ONLY'],
        extra_includes=[IR / 'fmtinc', IR / 'spvinc'], compile_args=['-O0', '-g0'],
        link_args=[*objects, '-Wl,--unresolved-symbols=ignore-all']))

# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of TC-M1 (docs/draw-path-plan.md 32.96 item 2, 32.100 BC4-D2) on the shared assertion-only executor:
video_core/texture_cache/handle_table_cache.h (the four-way cache) and compact_texture_table.h (the 8-byte memos) are mutated
on a copy, one at a time, and the [handle-table-cache] cases of native_shader.cpp run against it (the decode and its bound
are mutated in buffer_texture_record_mutants.py, 'tc-' names).

Usage: python3 handle_table_cache_mutants.py [mutation-name...]   (builds the IR objects through ir_suite.sh first)"""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tools/common'))
import header_mutants  # noqa: E402
IR = Path(os.environ.get('NATIVE_IR_OUT', Path(os.environ.get('TMPDIR', '/tmp')) / 'native-ir'))
OUT = Path(os.environ.get('NATIVE_HANDLE_TABLE_CACHE_MUTANTS_OUT', Path(os.environ.get('TMPDIR', '/tmp')) / 'native-handle-table-cache-mutants'))
SPEC = '[handle-table-cache]'

# Each pattern must occur exactly once in its header.
CACHE = {
    'hit-ignores-cacheable': ('return entry.valid && entry.cacheable && entry.key == key', 'return entry.valid && entry.key == key'),
    'hit-ignores-key': ('entry.cacheable && entry.key == key && entry.bytes.size()', 'entry.cacheable && entry.bytes.size()'),
    'hit-ignores-bytes': ('(view.empty() || std::memcmp(entry.bytes.data(), view.data(), view.size()) == 0)', 'true'),
    'hit-compares-a-prefix': ('entry.bytes.size() == view.size() &&', 'entry.bytes.size() >= view.size() &&'),
    # BC4-D2: the last table again is tested with one pass over the bytes, without hashing them.
    'mru-hashes-first': ('        Entry& mru = group.Mru();\n        if (Matches(mru, key, view)) {', '        ++counters.hashes;\n        Entry& mru = group.Mru();\n        if (Matches(mru, key, view)) {'),
    'mru-not-tested-first': ('        if (Matches(mru, key, view)) {\n            ++counters.mru_hits;\n            return {&mru, 0};\n        }', ''),
    'hash-filter-inverted': ('way.valid && way.bytes_hash == probe.hash && Matches', 'way.valid && way.bytes_hash != probe.hash && Matches'),
    'older-hit-not-promoted': ('                    Promote(group, rank);\n                    ++counters.other_hits;', '                    ++counters.other_hits;'),
    'older-ways-not-searched': ('for (size_t rank = 1; rank < kWays; ++rank) {\n                Entry& way', 'for (size_t rank = 1; rank < 1; ++rank) {\n                Entry& way'),
    'miss-not-counted': ('        ++counters.misses;\n        return probe;', '        return probe;'),
    'fill-evicts-the-most-recent': ('        size_t rank = kWays - 1; // the least recently used way', '        size_t rank = 0; // the least recently used way'),
    'fill-not-promoted': ('        Promote(group, rank);\n        Entry& entry = group.Mru();', '        Entry& entry = group.Mru();'),
    'fill-keeps-cacheable': ('        entry.cacheable = cacheable;', '        entry.cacheable = true;'),
    'fill-not-valid': ('        entry.valid = true;\n        return entry;', '        return entry;'),
    'fill-keeps-key': ('        entry.key = key;\n', ''),
    'fill-keeps-bytes': ('        entry.bytes.assign(view.begin(), view.end());\n', ''),
    'fill-hash-lost': ('entry.bytes_hash = large ? 0 : hash;', 'entry.bytes_hash = 0;'),
    'large-tables-multiway': ('static constexpr size_t kMaxMultiWayBytes = 64 * 1024;', 'static constexpr size_t kMaxMultiWayBytes = 1024 * 1024;'),
    # BC4-B1: one way per group keeps large storage. BC4-B2: a way is valid only once the table is built.
    'b1-large-way-ignored': ('        if (large && group.large_way != kNoWay) {', '        if (false && large && group.large_way != kNoWay) {'),
    'b1-large-storage-kept': ('            entry.ReleaseStorage(); // the large way takes a small table: its large storage goes\n', ''),
    'b1-large-way-not-recorded': ('        if (large) {\n            group.large_way = group.order[0];\n        }', '        if (large) {\n        }'),
    'b1-large-way-never-cleared': ('            group.large_way = kNoWay;\n        }\n        if (large) {', '        }\n        if (large) {'),
    # 32.109: the small ways keep at most kMaxMultiWayBytes even where assign grows geometrically (MSVC).
    'b1-small-growth-geometric': ('        if (!large && view.size() > entry.bytes.capacity()) {', '        if (false) {'),
    'b1-small-reserve-short': ('            entry.bytes.reserve(view.size());', '            entry.bytes.reserve(view.size() / 2);'),
    'b1-find-ignores-the-large-way': ('if (group.large_way != kNoWay && group.large_way != group.order[0] && Matches(group.ways[group.large_way], key, view)) {', 'if (false) {'),
    'b2-valid-before-the-build': ('        entry.valid = false; // until the table is built\n', '        entry.valid = true;\n'),
    'b2-valid-never': ('        build(entry.compact);\n        entry.valid = true;\n        return entry;', '        build(entry.compact);\n        return entry;'),
    'b2-key-kept-from-the-failed-build': ('        entry.key = key;\n        entry.cacheable = cacheable;\n', '        entry.key = key;\n        entry.valid = true;\n        entry.cacheable = cacheable;\n'),
    'group-per-lookup': ('            if (group.desc == desc) {\n                return group;\n            }', ''),
    'promote-lost': ('        group.order[0] = way;', '        group.order[0] = group.order[0];'),
    'promote-no-shift': ('        for (size_t i = rank; i > 0; --i) {\n            group.order[i] = group.order[i - 1];\n        }', ''),
}
COMPACT = {
    'memo-wrap-keeps-entries': ('        u16 generation{};\n\n        void Reset() noexcept {\n            if (++generation == 0) {\n                entries.fill({});\n                generation = 1;', '        u16 generation{};\n\n        void Reset() noexcept {\n            if (++generation == 0) {\n                generation = 1;'),
    'memo-wrap-to-zero': ('        u16 generation{};\n\n        void Reset() noexcept {\n            if (++generation == 0) {\n                entries.fill({});\n                generation = 1;', '        u16 generation{};\n\n        void Reset() noexcept {\n            if (++generation == 0) {\n                entries.fill({});\n                generation = 0;'),
    'memo-ignores-key': ('(key ^ (key >> 13) ^ (key >> 21)) & (Size - 1))];\n            if (entry.generation == generation && entry.key == key) {\n                return {entry.slot, false};', '(key ^ (key >> 13) ^ (key >> 21)) & (Size - 1))];\n            if (entry.generation == generation) {\n                return {entry.slot, false};'),
    'memo-ignores-generation': ('(key ^ (key >> 13) ^ (key >> 21)) & (Size - 1))];\n            if (entry.generation == generation && entry.key == key) {\n                return {entry.slot, false};', '(key ^ (key >> 13) ^ (key >> 21)) & (Size - 1))];\n            if (entry.key == key) {\n                return {entry.slot, false};'),
    'memo-never-reset': ('            tic_slots.Reset();\n            tsc_slots.Reset();\n            pair_slots.Reset();\n            for (size_t element = 0; element < handles.size(); ++element) {\n                const auto [tic, tsc] = handles[element];\n                const bool is_excluded = excluded[element] != 0;\n                const auto [tic_slot, new_tic] = tic_slots.Get(tic, static_cast<u32>(unique_tics.size()));\n                if (new_tic) {\n                    unique_tics.push_back(tic);\n                }\n                const auto [tsc_slot, new_tsc] = tsc_slots.Get(tsc, static_cast<u32>(unique_tscs.size()));\n                if (new_tsc) {\n                    unique_tscs.push_back(tsc);\n                }\n                const u32 key', '            for (size_t element = 0; element < handles.size(); ++element) {\n                const auto [tic, tsc] = handles[element];\n                const bool is_excluded = excluded[element] != 0;\n                const auto [tic_slot, new_tic] = tic_slots.Get(tic, static_cast<u32>(unique_tics.size()));\n                if (new_tic) {\n                    unique_tics.push_back(tic);\n                }\n                const auto [tsc_slot, new_tsc] = tsc_slots.Get(tsc, static_cast<u32>(unique_tscs.size()));\n                if (new_tsc) {\n                    unique_tscs.push_back(tsc);\n                }\n                const u32 key'),
    'pair-key-ignores-exclusion': ('(is_excluded ? (u32{1} << 31) : 0U)', '0U'),
    'pair-key-overlaps': ('const u32 key = tic_slot | (tsc_slot << 16)', 'const u32 key = tic_slot | (tsc_slot << 9)'),
    'pair-key-ignores-tsc': ('const u32 key = tic_slot | (tsc_slot << 16)', 'const u32 key = tic_slot'),
    'compact-past-the-limit': ('static constexpr size_t kCompactElementLimit = 0x8000;', 'static constexpr size_t kCompactElementLimit = 0x40000;'),
    'compact-memo-returns-the-wrong-slot': ('entry = Entry{key, generation, static_cast<u16>(next)};\n            return {next, true};', 'entry = Entry{key, generation, static_cast<u16>(next)};\n            return {next + 1, true};'),
}


if __name__ == '__main__':
    build = subprocess.run(['sh', str(HERE / 'ir_suite.sh')], env={**os.environ, 'NATIVE_IR_BUILD_ONLY': '1'})
    if build.returncode:
        print('EXECUTOR ERROR: the IR objects do not build; no mutation result is valid', file=sys.stderr)
        raise SystemExit(2)
    objects = sorted(str(p) for p in (IR / 'obj').glob('*.o'))
    if not objects:
        print('EXECUTOR ERROR: the IR objects are not where expected', file=sys.stderr)
        raise SystemExit(2)
    argv = sys.argv[1:]
    unknown = set(argv) - set(CACHE) - set(COMPACT)
    if unknown:
        print('unknown mutation: ' + ', '.join(sorted(unknown)), file=sys.stderr)
        raise SystemExit(2)
    status = 0
    for header_rel, mutations, label in (('video_core/texture_cache/handle_table_cache.h', CACHE, 'handle table cache'),
                                         ('video_core/texture_cache/compact_texture_table.h', COMPACT, 'compact table')):
        chosen = [name for name in argv if name in mutations]
        if argv and not chosen:
            continue
        result = header_mutants.main(
            ROOT, ROOT / 'src' / header_rel, header_rel, ROOT / 'src/tests/video_core/native_shader.cpp', SPEC, mutations,
            OUT / label.replace(' ', '-'), label + ' mutants', chosen, warnings=['-w', '-DFMT_HEADER_ONLY'],
            extra_includes=[IR / 'fmtinc', IR / 'spvinc'], compile_args=['-O0', '-g0'],
            link_args=[*objects, '-Wl,--unresolved-symbols=ignore-all'])
        status = status or result
    raise SystemExit(status)

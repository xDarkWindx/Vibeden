# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of the record a one-element buffer-backed descriptor reads for each draw (docs/native-shader-gaps.md S13.28
item 5) on the shared assertion-only executor: video_core/texture_cache/buffer_texture_record.h is mutated on a copy and the
[buffer-texture-record] cases of native_shader.cpp run against it, one case at a time.

Usage: python3 buffer_texture_record_mutants.py [mutation-name...]   (builds the IR objects through ir_suite.sh first)"""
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
OUT = Path(os.environ.get('NATIVE_BUFFER_TEXTURE_RECORD_MUTANTS_OUT', Path(os.environ.get('TMPDIR', '/tmp')) / 'native-buffer-texture-record-mutants'))
HEADER_REL = 'video_core/texture_cache/buffer_texture_record.h'
SPEC = '[buffer-texture-record]'

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    'undefined-index-read-as-zero': ('    if (!index) {\n        return {Outcome::IndexUndefined};\n    }', '    if (false) {\n        return {Outcome::IndexUndefined};\n    }\n    const u32 index_value = index.value_or(0U);'),
    'size-check-off-by-one-late': ('    if (record + high > size) {', '    if (record + high > size + 1) {'),
    'size-check-off-by-one-early': ('    if (record + high > size) {', '    if (record + high >= size) {'),
    'size-check-ignores-the-tag-words': ('    if (record + high > size) {', '    if (record + source.offset + sizeof(u32) > size) {'),
    'size-check-missing': ('    if (record + high > size) {\n        return {Outcome::IndexOutsideTable};\n    }', ''),
    'no-table-accepted': ('    if (!base) {\n        return {Outcome::RecordUnmapped};\n    }\n', ''),
    # S13.33, D7: no table is told apart before the size.
    'no-table-checked-after-the-size': ('    if (!base) {\n        return {Outcome::RecordUnmapped};\n    }\n    const u64 record = u64{*index} * source.stride;', '    const u64 record = u64{*index} * source.stride;\n    if (!base && record + high <= size) {\n        return {Outcome::RecordUnmapped};\n    }'),
    'wrapping-table-accepted': ('    if (base + size < base || !prepare(base + record + low, high - low)) {', '    if (!prepare(base + record + low, high - low)) {'),
    'unmapped-accepted': ('    if (base + size < base || !prepare(base + record + low, high - low)) {', '    if (base + size < base || !(prepare(base + record + low, high - low) || true)) {'),
    'prepare-only-the-handle-word': ('!prepare(base + record + low, high - low)', '!prepare(base + record + source.offset, sizeof(u32))'),
    'prepare-whole-table': ('!prepare(base + record + low, high - low)', '!prepare(base, size)'),
    'exclusion-ignored': ('        if (exclusion.mask && exclusion.Matches(read(base + record + exclusion.offset))) {\n            return {Outcome::Excluded};\n        }', ''),
    'exclusion-word-misplaced': ('exclusion.Matches(read(base + record + exclusion.offset))', 'exclusion.Matches(read(base + record + source.offset))'),
    'handle-word-misplaced': ('split(read(base + record + source.offset))', 'split(read(base + record))'),
    'tic-limit-ignored': ('    if (tic > tic_limit || tsc > tsc_limit) {', '    if (tsc > tsc_limit) {'),
    'tsc-limit-ignored': ('    if (tic > tic_limit || tsc > tsc_limit) {', '    if (tic > tic_limit) {'),
    'tic-limit-off-by-one': ('    if (tic > tic_limit || tsc > tsc_limit) {', '    if (tic >= tic_limit || tsc > tsc_limit) {'),
    'tsc-limit-off-by-one': ('    if (tic > tic_limit || tsc > tsc_limit) {', '    if (tic > tic_limit || tsc >= tsc_limit) {'),
    'invalid-exclusion-accepted': ('        if (exclusion.offset > source.stride || source.stride - exclusion.offset < sizeof(u32)) {\n            return {Outcome::InvalidExclusion};\n        }', ''),
    'key-ignores-the-tic': ('return valid && tic == other_tic && tsc == other_tsc && excluded == other_excluded;', 'return valid && tsc == other_tsc && excluded == other_excluded;'),
    'key-ignores-the-tsc': ('return valid && tic == other_tic && tsc == other_tsc && excluded == other_excluded;', 'return valid && tic == other_tic && excluded == other_excluded;'),
    'key-ignores-the-exclusion': ('return valid && tic == other_tic && tsc == other_tsc && excluded == other_excluded;', 'return valid && tic == other_tic && tsc == other_tsc;'),
    'key-matches-before-the-first-build': ('return valid && tic == other_tic && tsc == other_tsc && excluded == other_excluded;', 'return tic == other_tic && tsc == other_tsc && excluded == other_excluded;'),
    'key-never-set': ('        valid = true;\n        tic = new_tic;', '        tic = new_tic;'),
    # S13.33, S13c-B4: the limited log lines, the unbound constant buffer of the index among them.
    'unbound-never-reported': ('        if (!unbound || cbuf_unbound >= LIMIT) {', '        if (true) {'),
    'unbound-reported-without-a-limit': ('        if (!unbound || cbuf_unbound >= LIMIT) {', '        if (!unbound) {'),
    'bound-reported-as-unbound': ('        if (!unbound || cbuf_unbound >= LIMIT) {', '        if (cbuf_unbound >= LIMIT) {'),
    'unbound-shares-the-count-of-an-outcome': ('        ++cbuf_unbound;\n        return true;', '        return TakeOutcome(SingleRecordOutcome::RecordUnmapped);'),
    'resolved-reported-as-a-case': ('        if (outcome == SingleRecordOutcome::Resolved || outcome == SingleRecordOutcome::Excluded) {', '        if (outcome == SingleRecordOutcome::Excluded) {'),
    'excluded-reported-as-a-case': ('        if (outcome == SingleRecordOutcome::Resolved || outcome == SingleRecordOutcome::Excluded) {', '        if (outcome == SingleRecordOutcome::Resolved) {'),
    'outcome-reported-without-a-limit': ('        if (logged >= LIMIT) {\n            return false;\n        }', ''),
    'outcomes-share-one-count': ('        u32& logged = outcomes[static_cast<size_t>(outcome)];', '        u32& logged = outcomes[0];'),
    # S13.33, D6: a record that is not a handle binds the host's null ids with no lookup.
    'null-record-still-looked-up': ('    block.views_reused = true;\n', ''),
    'null-record-view-not-set': ('    std::ranges::fill(view_ids.subspan(block.view_ids, table.unique_tics.size()), NULL_IMAGE_VIEW_ID);\n', ''),
    'null-record-sampler-not-set': ('    std::ranges::fill(sampler_ids.subspan(block.sampler_ids, table.unique_tscs.size()), NULL_SAMPLER_ID);\n', ''),
    'null-record-ids-at-the-start': ('view_ids.subspan(block.view_ids, table.unique_tics.size())', 'view_ids.subspan(0, table.unique_tics.size())'),
    'null-record-samplers-at-the-start': ('sampler_ids.subspan(block.sampler_ids, table.unique_tscs.size())', 'sampler_ids.subspan(0, table.unique_tscs.size())'),
    # S13.35: a word of the index past the bound size of its constant buffer reads zero.
    'index-word-size-ignored': ('    if (u64{offset} + sizeof(u32) > size) {', '    if (false) {'),
    'index-word-size-checks-the-first-byte': ('    if (u64{offset} + sizeof(u32) > size) {', '    if (u64{offset} >= size) {'),
    'index-word-size-off-by-one': ('    if (u64{offset} + sizeof(u32) > size) {', '    if (u64{offset} + sizeof(u32) >= size) {'),
    'index-word-size-wraps': ('    if (u64{offset} + sizeof(u32) > size) {', '    if (offset + static_cast<u32>(sizeof(u32)) > size) {'),
    'index-word-unbound-read-by-size': ('    if (!enabled) {\n        return IndexWordSource::NotBound;\n    }\n', ''),
    'index-word-past-size-named-not-bound': ('    case IndexWordSource::PastBoundSize: return "is read past the bound size";', '    case IndexWordSource::PastBoundSize: return "is not bound";'),
    'record-stride-ignored': ('    const u64 record = u64{*index} * source.stride;', '    const u64 record = u64{*index} * 32;'),
    'index-narrowed': ('    const u64 record = u64{*index} * source.stride;', '    const u64 record = u64{static_cast<u16>(*index)} * source.stride;'),
    # S13.43 item 2 (S13d): the elements of a buffer-backed table.
    'table-validated-before-the-tag': (
        '    for (const auto& field : source.exclusions) {\n        if (field.mask && field.Matches(read(element_start + field.offset))) {\n            return TableElement{TableElementOutcome::Excluded};\n        }\n    }\n    const auto [element_tic, element_tsc] = split(read(element_start + source.offset));\n    if (element_tic > tic_limit || element_tsc > tsc_limit) {\n        return TableElement{TableElementOutcome::HandleOutsideLimits};\n    }',
        '    const auto [element_tic, element_tsc] = split(read(element_start + source.offset));\n    if (element_tic > tic_limit || element_tsc > tsc_limit) {\n        return TableElement{TableElementOutcome::HandleOutsideLimits};\n    }\n    for (const auto& field : source.exclusions) {\n        if (field.mask && field.Matches(read(element_start + field.offset))) {\n            return TableElement{TableElementOutcome::Excluded};\n        }\n    }'),
    'table-tic-limit-exclusive': ('    if (element_tic > tic_limit || element_tsc > tsc_limit) {', '    if (element_tic >= tic_limit || element_tsc > tsc_limit) {'),
    'table-tsc-limit-exclusive': ('    if (element_tic > tic_limit || element_tsc > tsc_limit) {', '    if (element_tic > tic_limit || element_tsc >= tsc_limit) {'),
    'table-tic-limit-ignored': ('    if (element_tic > tic_limit || element_tsc > tsc_limit) {', '    if (element_tsc > tsc_limit) {'),
    'table-tsc-limit-ignored': ('    if (element_tic > tic_limit || element_tsc > tsc_limit) {', '    if (element_tic > tic_limit) {'),
    'table-outside-check-missing': ('    if (element_start + element_end > size) {\n        return TableElement{TableElementOutcome::OutsideBuffer};\n    }\n', ''),
    'table-outside-off-by-one': ('    if (element_start + element_end > size) {', '    if (element_start + element_end >= size) {'),
    'table-outside-ignores-the-tag-words': ('        element_end = (std::max)(element_end, u64{field.offset} + sizeof(u32));\n', ''),
    'table-outside-checked-after-reading': (
        '    if (element_start + element_end > size) {\n        return TableElement{TableElementOutcome::OutsideBuffer};\n    }\n    for (const auto& field : source.exclusions) {\n        if (field.mask && field.Matches(read(element_start + field.offset))) {',
        '    for (const auto& field : source.exclusions) {\n        if (element_start + element_end > size) {\n            (void)read(element_start + source.offset);\n            return TableElement{TableElementOutcome::OutsideBuffer};\n        }\n        if (field.mask && field.Matches(read(element_start + field.offset))) {'),
    'table-invalid-exclusion-accepted': ('        if (field.offset > source.stride || source.stride - field.offset < sizeof(u32)) {\n            return TableElement{TableElementOutcome::InvalidExclusion};\n        }\n', ''),
    'table-null-is-an-error': ('        handles.emplace_back(0U, 0U);\n        excluded[index] = 1;', '        result.invalid_exclusion = true;\n        return result;'),
    'table-null-pair-not-normalized': ('        handles.emplace_back(0U, 0U);', '        handles.emplace_back(split(read(u64{index} * source.stride + source.offset)));'),
    'table-null-not-excluded': ('        handles.emplace_back(0U, 0U);\n        excluded[index] = 1;', '        handles.emplace_back(0U, 0U);'),
    'table-null-not-reported': ('        on_null(index, element.outcome);\n', ''),
    'table-first-element-skipped': ('    for (u32 index = 0; index < count; ++index) {\n        const TableElement element', '    for (u32 index = 1; index < count; ++index) {\n        const TableElement element'),
    # TC-M1 (docs/draw-path-plan.md 32.96 item 2): the layout of a table lifted out of the decode loop, and its bound.
    'tc-layout-invalid-exclusion-ignored': ('            layout.invalid_exclusion = count != 0;', '            layout.invalid_exclusion = false;'),
    'tc-layout-invalid-exclusion-for-no-elements': ('            layout.invalid_exclusion = count != 0;', '            layout.invalid_exclusion = true;'),
    'tc-layout-element-end-ignores-the-exclusions': ('        layout.element_end = (std::max)(layout.element_end, u64{field.offset} + sizeof(u32));\n', ''),
    'tc-layout-in-bounds-off-by-one': ('(size - layout.element_end) / source.stride + 1;', '(size - layout.element_end) / source.stride;'),
    'tc-layout-in-bounds-one-too-many': ('(size - layout.element_end) / source.stride + 1;', '(size - layout.element_end) / source.stride + 2;'),
    'tc-layout-zero-stride-has-no-element': ('        layout.in_bounds_count = count;\n    } else {', '        layout.in_bounds_count = 0;\n    } else {'),
    'tc-layout-too-small-table-fits': ('    if (layout.element_end > size) {\n        layout.in_bounds_count = 0;', '    if (false) {\n        layout.in_bounds_count = 0;'),
    'tc-decode-invalid-not-reported': ('        result.invalid_exclusion = true;\n        return result;\n    }\n    handles.reserve(count);', '        return result;\n    }\n    handles.reserve(count);'),
    'tc-decode-outside-buffer-from-one-too-late': ('            if (index >= layout.in_bounds_count) {', '            if (index > layout.in_bounds_count) {'),
    'tc-decode-first-exclusion-only': ('field < layout.active_count; ++field', 'field < 1 && field < layout.active_count; ++field'),
    'tc-decode-limits-not-strict': ('            const auto [tic, tsc] = split(read(start + source.offset));\n            if (tic > tic_limit || tsc > tsc_limit) {', '            const auto [tic, tsc] = split(read(start + source.offset));\n            if (tic >= tic_limit || tsc > tsc_limit) {'),
    'tc-decode-limits-ignore-tsc': ('            const auto [tic, tsc] = split(read(start + source.offset));\n            if (tic > tic_limit || tsc > tsc_limit) {', '            const auto [tic, tsc] = split(read(start + source.offset));\n            if (tic > tic_limit) {'),
    'tc-decode-excluded-not-marked': ('                    handles.emplace_back(0U, 0U);\n                    excluded[index] = 1;\n                    on_null(index, TableElementOutcome::Excluded);', '                    handles.emplace_back(0U, 0U);\n                    on_null(index, TableElementOutcome::Excluded);'),
    'tc-decode-outcomes-not-counted': ('                ++result.outcomes[static_cast<size_t>(TableElementOutcome::Excluded)];\n', ''),
    'tc-decode-null-not-told': ('                on_null(index, TableElementOutcome::OutsideBuffer);\n', ''),
    'tc-decode-handle-not-split': ('            handles.emplace_back(tic, tsc);\n        }\n    };', '            handles.emplace_back(tsc, tic);\n        }\n    };'),
    'tc-needed-wraps': ('    const u64 end = last_start > ~u64{0} - element_end ? ~u64{0} : last_start + element_end;', '    const u64 end = last_start + element_end;'),
    'tc-needed-of-no-elements': ('    if (count == 0) {\n        return 0;\n    }\n    const u64 last_start', '    const u64 last_start'),
    'tc-needed-ignores-the-size': ('    return (std::min)(u64{source.size}, end);', '    return end;'),
    'tc-needed-counts-one-more-element': ('const u64 last_start = u64{count - 1} * source.stride;', 'const u64 last_start = u64{count} * source.stride;'),
    # BC4-D5: the specialised loop of a table with no exclusion.
    'tc-decode-always-without-exclusions': ('        if (layout.active_count == 0) {\n            run(read, std::false_type{});', '        if (true) {\n            run(read, std::false_type{});'),
    'tc-decode-no-exclusion-loop-reads-the-handle-first-word': ('            const auto [tic, tsc] = split(read(start + source.offset));\n            if (tic > tic_limit || tsc > tsc_limit) {', '            const auto [tic, tsc] = split(read(start));\n            if (tic > tic_limit || tsc > tsc_limit) {'),
    'table-stale-handles-kept': ('    handles.clear();\n    handles.reserve(count);', '    handles.reserve(count);'),
    'table-warnings-unlimited': ('        if (lines >= LIMIT) {\n            return false;\n        }', ''),
    'table-warnings-share-one-count': ('        u32& lines = logged_by_outcome[static_cast<size_t>(outcome)];', '        u32& lines = logged_by_outcome[0];'),
    'table-excluded-logged': ('        if (outcome == TableElementOutcome::Handle || outcome == TableElementOutcome::Excluded) {', '        if (outcome == TableElementOutcome::Handle) {'),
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
    unknown = set(argv) - set(MUTATIONS)
    if unknown:
        print('unknown mutation: ' + ', '.join(sorted(unknown)), file=sys.stderr)
        raise SystemExit(2)
    raise SystemExit(header_mutants.main(
        ROOT, ROOT / 'src' / HEADER_REL, HEADER_REL, ROOT / 'src/tests/video_core/native_shader.cpp', SPEC, MUTATIONS, OUT,
        'buffer texture record mutants', argv, warnings=['-w', '-DFMT_HEADER_ONLY'],
        extra_includes=[IR / 'fmtinc', IR / 'spvinc'], compile_args=['-O0', '-g0'],
        link_args=[*objects, '-Wl,--unresolved-symbols=ignore-all']))

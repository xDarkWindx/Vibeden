# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of the view selection of buffer-backed texture records (docs/native-shader-gaps.md S13.11 and S13.15) on
the shared assertion-only executor: video_core/texture_cache/buffer_texture_view.h is mutated on a copy and the
[buffer-texture-view] cases of native_shader.cpp run against it, one case at a time, linked with the IR objects of
ir_suite.sh (the test file is the whole native_shader.cpp).

Usage: python3 buffer_texture_view_mutants.py [mutation-name...]   (builds the IR objects through ir_suite.sh first)"""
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
OUT = Path(os.environ.get('NATIVE_BUFFER_TEXTURE_VIEW_MUTANTS_OUT', Path(os.environ.get('TMPDIR', '/tmp')) / 'native-buffer-texture-view-mutants'))
HEADER_REL = 'video_core/texture_cache/buffer_texture_view.h'
SPEC = '[buffer-texture-view]'

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    'empty-record-used': ('if (in.empty_slot) return BufferTextureView::NullEmpty;', '(void)0;'),
    'integer-format-accepted': ('if (in.integer_format) return BufferTextureView::NullInteger;', '(void)0;'),
    'other-type-handle-accepted': ('if (!in.has_handle) return BufferTextureView::NullNoHandle;', '(void)0;'),
    'aspect-ignored': ('if (in.aspect != ViewAspect::Depth) return BufferTextureView::NullNotDepth;', '(void)0;'),
    'color-accepted-for-depth': ('if (in.aspect != ViewAspect::Depth) return', 'if (in.aspect != ViewAspect::Depth && in.aspect != ViewAspect::Color) return'),
    'stencil-accepted-for-depth': ('if (in.aspect != ViewAspect::Depth) return', 'if (in.aspect != ViewAspect::Depth && in.aspect != ViewAspect::Stencil) return'),
    'combined-accepted-for-depth': ('if (in.aspect != ViewAspect::Depth) return', 'if (in.aspect != ViewAspect::Depth && in.aspect != ViewAspect::DepthStencil) return'),
    'compare-support-ignored': ('if (!in.supports_depth_compare) return BufferTextureView::NullNoDepthCompare;', '(void)0;'),
    'depth-rule-on-color-descriptors': ('if (in.descriptor_depth) {', 'if (true) {'),
    # S13.47: one warning per distinct combination, up to the limit.
    'warning-repeats-said': ('            return Action::Repeat;', '            return Action::Log;'),
    'warning-without-limit': ('        if (seen.size() < LIMIT) {', '        if (true) {'),
    'warning-limit-said-again': ('        if (!limit_said) {\n            limit_said = true;', '        if (true) {\n            limit_said = true;'),
    # S13.47: the bind mode of buffer_table_depth_on_color.
    'bind-accepts-stencil': ('if (in.aspect == ViewAspect::Color && in.bind_color_under_depth)', 'if ((in.aspect == ViewAspect::Color || in.aspect == ViewAspect::Stencil) && in.bind_color_under_depth)'),
    'bind-accepts-integer': ('if (in.integer_format) return BufferTextureView::NullInteger;', 'if (in.integer_format && !in.bind_color_under_depth) return BufferTextureView::NullInteger;'),
    'null-accepts-colour': ('if (in.aspect == ViewAspect::Color && in.bind_color_under_depth)', 'if (in.aspect == ViewAspect::Color)'),
    'bind-binds-as-plain-use': ('return BufferTextureView::UseColorUnderDepth;', 'return BufferTextureView::Use;'),
    # S16.37: the policy buffer_table_depth_compare=null.
    'null-depth-policy-ignored': ('    if (in.descriptor_depth && in.null_depth_compare &&', '    if (false &&'),
    'null-depth-policy-on-colour-descriptors': ('    if (in.descriptor_depth && in.null_depth_compare &&', '    if (in.null_depth_compare &&'),
    'null-depth-policy-hides-own-reason': ('        (chosen == BufferTextureView::Use || chosen == BufferTextureView::UseColorUnderDepth)) {', '        true) {'),
    'null-depth-policy-skips-colour-under-depth': ('        (chosen == BufferTextureView::Use || chosen == BufferTextureView::UseColorUnderDepth)) {', '        chosen == BufferTextureView::Use) {'),
    'warning-ignores-format': ('        bool operator==(const Combination&) const = default;',
                               '        bool operator==(const Combination& o) const { return choice == o.choice && type == o.type && depth == o.depth; }'),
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
        'buffer texture view mutants', argv, warnings=['-w', '-DFMT_HEADER_ONLY'],
        extra_includes=[IR / 'fmtinc', IR / 'spvinc'], compile_args=['-O0', '-g0'],
        link_args=[*objects, '-Wl,--unresolved-symbols=ignore-all']))

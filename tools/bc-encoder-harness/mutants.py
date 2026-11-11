#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Assertion-only mutations of bc_encoder.comp (inventory 7.11.7 and 7.11.9) and of the shared
push-constant layout (bc_transcode.h). Needs the binary and SPIR-V that gpu.sh builds.

Each mutation runs one named case on Vulkan and must be killed by a normal assertion; the property
the oracle names in the failure (P1..P5) must be the one the design expects. The unmutated shader is
the control and must fail no case. Compiler/validator errors, signals, exceptions and empty
selections stop the runner (tools/common/catch2_executor.py)."""
import os
from pathlib import Path
import re
import subprocess
import sys
sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/common'))
from catch2_executor import case_spec, list_cases, run_case, run_controls

OUT = Path(os.environ.get('BC_ENCODER_OUT', '/tmp/bc-encoder-harness'))
MUT = OUT / 'mutants'
MUT.mkdir(parents=True, exist_ok=True)
ENV = os.environ.copy()
ENV['BC_ENCODER_SPV'] = str(OUT / 'encoder.spv')
ENV['ASTC_DECODER_SPV'] = str(OUT / 'decoder.spv')
GPU = OUT / 'gpu'
if not GPU.exists():
    raise RuntimeError('run tools/bc-encoder-harness/gpu.sh first')
PROTOCOL = run_controls(MUT / 'controls', ENV)
SHADER = ROOT / 'src/video_core/host_shaders/bc_encoder.comp'
HEADER = ROOT / 'src/video_core/texture_cache/bc_transcode.h'
CXX = ENV.get('CXX', 'g++')

cases = list_cases(GPU, '[bc-encoder-gpu]', ENV)
for i, case in enumerate(cases):
    if run_case(GPU, case_spec(case), ENV, MUT / f'control-{i}.xml', PROTOCOL) != 'pass':
        raise RuntimeError(f'unmutated control failed: {case}')
print(f'control: 0/{len(cases)} cases failed', flush=True)


def killed(binary, name, case, properties, env):
    log = MUT / (name + '.xml')
    if run_case(binary, case_spec(case), env, log, PROTOCOL) != 'kill':
        raise RuntimeError(f'{name} survived in {case}')
    seen = sorted(set(re.findall(r'\b(P[1-5]) layer', log.read_text())))
    if properties and not set(properties) & set(seen):
        raise RuntimeError(f'{name}: killed in {case} by {seen or "no named property"}, expected {properties}')
    print(f'{name}: assertion kill: {case} ({", ".join(seen) or "layout check"})', flush=True)


GROUPS = 'BC encoder two colour groups'
GRADIENT = 'BC encoder gradient along one axis'
BINARY = 'BC encoder binary alpha'
THRESHOLD = 'BC encoder BC1 alpha 127 and 128 in one block'
ALPHA91 = 'BC encoder BC3 alpha 0 255 and 91'
ANTI = 'BC encoder anticorrelated channels'
RAMP = 'BC encoder opaque grey ramp 0 to 255'
ALPHA128 = 'BC encoder BC3 constant alpha 128'
SINGLE = 'BC encoder single colour'

# (name, old, new, [(case, expected properties)])
SHADER_MUTATIONS = [
    ('index-wrong', 'if (distance < best_distance) {', 'if (distance > best_distance) {', [(GROUPS, ['P1'])]),
    ('endpoints-swapped', 'if (punch_through ? q0 > q1 : q0 < q1) {', 'if (punch_through ? q0 < q1 : q0 > q1) {',
     [(BINARY, ['P2']), (GRADIENT, ['P1'])]),
    ('bc1-alpha-ignored', 'any_transparent = any_transparent || IsTransparent(texels[y * 4 + x]);',
     'any_transparent = false;', [(BINARY, ['P2'])]),
    ('bc3-alpha-ignored', 'blocks[out_offset + block * 2u] = EncodeAlpha(texels);',
     'blocks[out_offset + block * 2u] = uvec2(0xFFFFu, 0u);', [(ALPHA91, ['P5'])]),
    ('channel-swapped', 'return (q.r << 11) | (q.g << 5) | q.b;', 'return (q.b << 11) | (q.g << 5) | q.r;',
     [(ANTI, ['P3'])]),
    ('inset-quarter', 'const vec3 inset = (e0 - e1) / 16.0;', 'const vec3 inset = (e0 - e1) / 4.0;', [(RAMP, ['P3'])]),
    ('orientation-ignored', 'if (covariance[c] < 0.0) {', 'if (false) {', [(ANTI, ['P3'])]),
    ('threshold-up', 'const float ALPHA_THRESHOLD = 0.5;', 'const float ALPHA_THRESHOLD = 0.51;', [(THRESHOLD, ['P2'])]),
    ('threshold-down', 'const float ALPHA_THRESHOLD = 0.5;', 'const float ALPHA_THRESHOLD = 0.49;', [(THRESHOLD, ['P2'])]),
    # 7.11.9: keep a0 = a1 = 128 and force every alpha index to 7, then to 6.
    ('alpha-equal-index-7', '    if (a0 == a1) {\n        return uvec2(bits_lo, bits_hi);',
     '    if (a0 == a1) {\n        return uvec2(bits_lo | 0xFFFF0000u, 0xFFFFFFFFu);', [(ALPHA128, ['P5'])]),
    ('alpha-equal-index-6', '    if (a0 == a1) {\n        return uvec2(bits_lo, bits_hi);',
     '    if (a0 == a1) {\n        return uvec2(bits_lo | 0x6DB60000u, 0xDB6DB6DBu);', [(ALPHA128, ['P5'])]),
]

source = SHADER.read_text()
count = 0
for name, old, new, targets in SHADER_MUTATIONS:
    if source.count(old) != 1:
        raise RuntimeError(f'{name}: mutation target absent or not unique')
    folder = MUT / name
    folder.mkdir(exist_ok=True)
    modified = folder / 'bc_encoder.comp'
    modified.write_text(source.replace(old, new, 1))
    spv = folder / 'encoder.spv'
    spv.unlink(missing_ok=True)
    subprocess.run([ENV.get('GLSLANGVALIDATOR', 'glslangValidator'), '-V', '-DUseUniformBlock=1', '--target-env',
                    'spirv1.3', '-o', str(spv), str(modified)], check=True, stdout=subprocess.DEVNULL)
    subprocess.run([ENV.get('SPIRV_VAL', 'spirv-val'), '--target-env', 'vulkan1.1', str(spv)], check=True)
    env = dict(ENV, BC_ENCODER_SPV=str(spv))
    for case, properties in targets:
        killed(GPU, name, case, properties, env)
    count += 1

# The push constants come from bc_transcode.h, which the production pass and gpu.cpp both call: the
# GPU test is rebuilt against a mutated copy and runs the production shader.
HEADER_MUTATIONS = [
    ('params-offset-in-bytes', '.out_offset = static_cast<std::uint32_t>(offset_bytes / 8),',
     '.out_offset = static_cast<std::uint32_t>(offset_bytes),', SINGLE),
    ('params-width-height-swapped', '.width = width,\n        .height = height,',
     '.width = height,\n        .height = width,', 'BC encoder edge blocks of a width and height not multiple of 4'),
]
header = HEADER.read_text()
for name, old, new, case in HEADER_MUTATIONS:
    if header.count(old) != 1:
        raise RuntimeError(f'{name}: mutation target absent or not unique')
    folder = MUT / name
    target = folder / 'video_core/texture_cache/bc_transcode.h'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(header.replace(old, new, 1))
    binary = folder / 'gpu'
    binary.unlink(missing_ok=True)
    with (folder / 'build.log').open('w') as log:
        subprocess.run([CXX, '-std=c++20', '-O2', '-I', str(folder), '-I', str(ROOT / 'src'),
                        str(ROOT / 'tools/bc-encoder-harness/gpu.cpp'), '-lCatch2Main', '-lCatch2',
                        '-l:libvulkan.so.1', '-o', str(binary)], check=True, stdout=log, stderr=subprocess.STDOUT)
    killed(binary, name, case, [], ENV)
    count += 1
print(f'{count} mutations killed by normal assertions', flush=True)

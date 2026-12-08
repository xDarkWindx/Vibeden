#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Differential oracle for the A64 JIT (dynarmic x64 backend). Run it on every JIT change, before the push.

The same random ARM64 programs (probe.cpp) run on two builds of src/dynarmic: a reference revision (default: the
last commit before the JIT optimizations) and the tree under test (default: the working tree, uncommitted changes
included). The final state of every program must match. The tree under test runs with everything on, with the
default EDEN_JIT_OFF, with everything off (shows changes that no key turns off), with random keys off, and on an
instrumented register allocator that (a) evicts a live value on every scratch allocation, (b) uses a register pool
the size of the Windows one, and (c) reports any value moved or spilled while a jump emitted by the same IR
instruction is still open ("ALLOC-AFTER-JUMP": the move runs on one path only, the allocator believes it always ran).

Exit status: 0 nothing found; 1 a difference, a crash or an allocation after a jump; 2 the tool could not run.

What it does not see: the five pinned registers and anything else that only exists on Windows (directpin and
selfloop with pins), a defect that is equal in both trees, FPSR (it varies with process history: counted, not
compared), and guest code the generator does not write. Green here is not a pass in the game.

Needs g++, make, libboost-dev and network access to raw.githubusercontent.com on the first run (fmt and xbyak
headers at the versions of cpmfile.json; --deps takes a folder that already has fmt/ and xbyak/). llvm-mc, when
present, disassembles the reduced cases. The first run builds both trees (several minutes); later runs rebuild only
what changed. Linux x86-64 only; host features are masked down to AVX2 (no AVX-512, no GFNI) unless
PROBE_ALL_FEATURES is set.
"""
import argparse
import io
import json
import os
import random
import re
import shutil
import subprocess
import sys
import tarfile
import time
from concurrent.futures import ThreadPoolExecutor

TOOL = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(TOOL))
DEFAULT_REF = '01eafaa0e7f0e582d3bbf3f5c4aa4d2e7b91b355'  # parent of c502c8d, the first JIT optimization commit
EXPORTED = ('src/dynarmic/src', 'src/common')
DYN = 'src/dynarmic/src/dynarmic'
FMT_FILES = ('args.h base.h chrono.h color.h compile.h core.h format-inl.h format.h os.h ostream.h printf.h ranges.h '
             'std.h xchar.h').split()
XBYAK_FILES = 'xbyak.h xbyak_mnemonic.h xbyak_util.h xbyak_bin2hex.h'.split()
MODES = [
    ('fastmem', {}),
    ('fastmem_edge', {'PROBE_EDGE': '15'}),
    ('pagetable', {'PROBE_PT': '1', 'PROBE_NOFASTMEM': '1', 'PROBE_EDGE': '15'}),
    ('pagetable_edge40', {'PROBE_PT': '1', 'PROBE_NOFASTMEM': '1', 'PROBE_EDGE': '40'}),
    ('mixed', {'PROBE_PT': '1', 'PROBE_EDGE': '15'}),
    ('mixed_noedge', {'PROBE_PT': '1'}),
]
TRIAGE_ORDER = ['all_off', 'all_on', 'default', 'random_off', 'small_pool', 'stress']
NOP = 'd503201f'
DEAD = 'dead0000dead0000'  # probe.cpp: the program never reached its end
BASE_ENV = {k: v for k, v in os.environ.items() if (not k.startswith('PROBE_') or k == 'PROBE_ALL_FEATURES') and k != 'EDEN_JIT_OFF'}


class ToolError(Exception):
    pass


def say(msg):
    print(time.strftime('%H:%M:%S ') + msg, flush=True)


def write_if_changed(path, data):
    if isinstance(data, str):
        data = data.encode()
    try:
        with open(path, 'rb') as f:
            if f.read() == data:
                return False
    except FileNotFoundError:
        pass
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)
    return True


def replace_once(text, old, new, what, count=1):
    if text.count(old) != count:
        raise ToolError(f'{what}: expected {count} match(es) of the anchor, found {text.count(old)}; the code changed shape, '
                        f'update tools/jit-oracle/jit_oracle.py\n  anchor: {old.strip()[:110]}')
    return text.replace(old, new)


# --- dependencies -------------------------------------------------------------------------------------------------
def fetch_deps(work, local):
    """fmt and xbyak headers at the versions the repository pins; xbyak gets two read-only accessors for the probe."""
    pins = json.load(open(f'{REPO}/cpmfile.json'))
    out = []
    for name, repo_path, files in (('fmt', 'include/fmt', FMT_FILES), ('xbyak', 'xbyak', XBYAK_FILES)):
        ver = pins[name]['version']
        root = f'{work}/deps/{name}-{ver}'
        out.append(root)
        if os.path.exists(f'{root}/.complete'):
            continue
        os.makedirs(f'{root}/{name}', exist_ok=True)
        for f in files:
            dst = f'{root}/{name}/{f}'
            if local:
                if not os.path.exists(f'{local}/{name}/{f}'):
                    raise ToolError(f'--deps: {local}/{name}/{f} not found')
                shutil.copyfile(f'{local}/{name}/{f}', dst)
                continue
            url = f'https://raw.githubusercontent.com/{pins[name]["repo"]}/{ver}/{repo_path}/{f}'
            r = subprocess.run(['curl', '-sS', '-f', '-m', '120', '-o', dst, url], capture_output=True, text=True)
            if r.returncode != 0:
                raise ToolError(f'download failed: {url}\n  {r.stderr.strip()}\n  (--deps <folder with fmt/ and xbyak/> uses local headers)')
        if name == 'xbyak':
            p = f'{root}/xbyak/xbyak.h'
            s = open(p).read()
            a = '\tbool hasUndefClabel() const { return hasUndefinedLabel_inner(clabelUndefList_); }\n'
            s = replace_once(s, a, a + '\tsize_t undefClabelCount() const { return clabelUndefList_.size(); }\n', 'xbyak label manager')
            b = '\tbool hasUndefinedLabel() const { return labelMgr_.hasUndefSlabel() || labelMgr_.hasUndefClabel(); }\n'
            s = replace_once(s, b, b + '\tsize_t undefLabelRefs() const { return labelMgr_.undefClabelCount(); }\n', 'xbyak code generator')
            open(p, 'w').write(s)
        open(f'{root}/.complete', 'w').close()
        say(f'{name} {ver} headers ready ({"copied from " + local if local else "downloaded"})')
    return out


# --- export and build ---------------------------------------------------------------------------------------------
def git(*args):
    r = subprocess.run(['git', '-C', REPO, *args], capture_output=True)
    if r.returncode != 0:
        raise ToolError(f'git {" ".join(args)}: {r.stderr.decode(errors="replace").strip()}')
    return r.stdout


def resolve(rev):
    r = subprocess.run(['git', '-C', REPO, 'rev-parse', '--verify', '-q', rev + '^{commit}'], capture_output=True, text=True)
    if r.returncode != 0:
        raise ToolError(f'revision {rev} is not in this clone (shallow clone? git fetch --unshallow origin dev)')
    return r.stdout.strip()


def files_of_rev(sha):
    with tarfile.open(fileobj=io.BytesIO(git('archive', sha, *EXPORTED))) as tar:
        for m in tar:
            if m.isfile():
                yield m.name, tar.extractfile(m).read()


def files_of_worktree():
    for top in EXPORTED:
        for root, _, names in os.walk(f'{REPO}/{top}'):
            for n in names:
                p = os.path.join(root, n)
                with open(p, 'rb') as f:
                    yield os.path.relpath(p, REPO), f.read()


def mask_host_features(data):
    """The cloud host has AVX-512; the target (Zen 3) does not, and the emitters differ a lot between the two."""
    s = data.decode()
    k = '    return f;\n#endif'
    s = replace_once(s, k, '''    if (!std::getenv("PROBE_ALL_FEATURES")) {
        f &= ~(HostFeature::AVX512F | HostFeature::AVX512CD | HostFeature::AVX512VL | HostFeature::AVX512BW | HostFeature::AVX512DQ |
               HostFeature::AVX512BITALG | HostFeature::AVX512VBMI | HostFeature::GFNI | HostFeature::WAITPKG);
    }
''' + k, 'host feature detection (block_of_code.cpp)')
    return ('#include <cstdlib>\n' + s).encode()


def export(tree, files):
    """Write only what changed, so make rebuilds only that."""
    seen = set()
    changed = 0
    for rel, data in files:
        if rel == f'{DYN}/backend/x64/block_of_code.cpp':
            data = mask_host_features(data)
        seen.add(rel)
        changed += write_if_changed(f'{tree}/{rel}', data)
    for top in EXPORTED:
        for root, _, names in os.walk(f'{tree}/{top}'):
            for n in names:
                p = os.path.join(root, n)
                if os.path.relpath(p, tree) not in seen:
                    os.remove(p)
                    changed += 1
    if f'{DYN}/backend/x64/block_of_code.cpp' not in seen:
        raise ToolError(f'{tree}: no x64 backend in the exported tree')
    return changed


def x64_sources(tree):
    skip = re.compile(r'arm64|loongarch64|riscv64|_windows\.cpp$|_macos\.cpp$|_generic\.cpp$')
    out = []
    for root, _, names in os.walk(f'{tree}/{DYN}'):
        for n in names:
            rel = os.path.relpath(os.path.join(root, n), tree)
            if n.endswith('.cpp') and not skip.search(rel):
                out.append(rel)
    return sorted(out)


PROBE_HOOK = r'''
#include <execinfo.h>
#include <cstdio>
#include <cstdlib>
#include <set>
#include "dynarmic/ir/opcodes.h"
namespace Dynarmic::Backend::X64 {
static size_t g_probe_snap = 0;
static const IR::Inst* g_probe_inst = nullptr;
static const bool g_probe_stress = std::getenv("PROBE_STRESS") != nullptr;
static const bool g_probe_few = std::getenv("PROBE_FEWREGS") != nullptr;
static unsigned g_probe_rot = 0;
// PROBE_FEWREGS: the general pool loses rsi, rdi and r12, as it does on Windows with five pinned registers.
static inline bool ProbeExcluded(HostLoc loc) {
    return g_probe_few && (loc == HostLoc::RSI || loc == HostLoc::RDI || loc == HostLoc::R12);
}
void ProbeInstBoundary(BlockOfCode& code, const IR::Inst* inst) {
    g_probe_snap = code.undefLabelRefs();
    g_probe_inst = inst;
}
// A relocation emitted while this IR instruction has a jump to a label not bound yet runs on one path only.
static void ProbeRelocation(BlockOfCode& code, const char* what) {
    if (!g_probe_inst) return;
    if (code.undefLabelRefs() <= g_probe_snap) return;
    void* frames[12];
    const int n = backtrace(frames, 12);
    static std::set<std::pair<int, unsigned long>> seen;
    unsigned long key = 0;
    for (int i = 2; i < n && i < 7; ++i) key = key * 1000003u + (unsigned long)frames[i];
    if (!seen.insert({int(g_probe_inst->GetOpcode()), key}).second) return;
    const auto name = IR::GetNameOf(g_probe_inst->GetOpcode());
    std::fprintf(stderr, "ALLOC-AFTER-JUMP %s op=%.*s open_jumps=%zu\n", what, int(name.size()), name.data(), code.undefLabelRefs() - g_probe_snap);
    backtrace_symbols_fd(frames + 1, n > 9 ? 8 : n - 1, 2);
}
}
'''


def instrument(tree):
    """Copies of a64_emit_x64.cpp and reg_alloc.cpp with the probe hooks; the tree itself is not touched."""
    x64 = f'{tree}/{DYN}/backend/x64'
    a = open(f'{x64}/a64_emit_x64.cpp').read()
    ns = 'namespace Dynarmic::Backend::X64 {'
    if ns not in a:
        raise ToolError('a64_emit_x64.cpp: namespace anchor not found')
    a = a.replace(ns, ns + '\nvoid ProbeInstBoundary(BlockOfCode& code, const IR::Inst* inst);', 1)
    loop = '    for (auto& inst : block.instructions) {'
    i = a.find('finish_this_inst:')
    j = a.rfind(loop, 0, i)
    if i < 0 or j < 0:
        raise ToolError('a64_emit_x64.cpp: emit loop anchor not found; update tools/jit-oracle/jit_oracle.py')
    a = a[:j] + loop + '\n        ProbeInstBoundary(code, &inst);' + a[j + len(loop):]
    a = replace_once(a, '    reg_alloc.AssertNoMoreUses();', '    ProbeInstBoundary(code, nullptr);\n    reg_alloc.AssertNoMoreUses();', 'a64_emit_x64.cpp block end')
    r = open(f'{x64}/reg_alloc.cpp').read()
    if ns not in r:
        raise ToolError('reg_alloc.cpp: namespace anchor not found')
    r = r.replace(ns, PROBE_HOOK + '\n' + ns, 1)
    w = 'reg_alloc.cpp'
    k = 'void RegAlloc::Move(BlockOfCode& code, HostLoc to, HostLoc from) noexcept {\n'
    r = replace_once(r, k, k + '    ProbeRelocation(code, "move");\n', w + ' Move')
    r = replace_once(r, '        EmitExchange(code, a, b);\n        std::swap', '        ProbeRelocation(code, "xchg");\n        EmitExchange(code, a, b);\n        std::swap', w + ' Exchange')
    k = '            } else if (i == HostLoc::RBP || (i >= HostLoc::R13 && i <= HostLoc::R15)) {'
    r = replace_once(r, k, k[:-3] + ' || (ProbeExcluded(i) && desired_locations.count() >= 8)) {', w + ' SelectARegister pool')
    k = '            } else if (loc_info.IsEmpty()) {\n                it_empty_candidate = i;\n                break;'
    r = replace_once(r, k, '''            } else if (loc_info.IsEmpty()) {
                if (g_probe_stress) { if (it_empty_candidate == HostLoc::FirstSpill) it_empty_candidate = i; continue; }
                it_empty_candidate = i;
                break;''', w + ' SelectARegister empty candidate')
    k = '''    auto const it_final = it_empty_candidate != HostLoc::FirstSpill
        ? it_empty_candidate : it_candidate != HostLoc::FirstSpill
        ? it_candidate : it_rex_candidate;'''
    r = replace_once(r, k, '''    auto it_final = it_empty_candidate != HostLoc::FirstSpill
        ? it_empty_candidate : it_candidate != HostLoc::FirstSpill
        ? it_candidate : it_rex_candidate;
    if (g_probe_stress) {
        // Evict a live value whenever one can be evicted.
        const bool flip = (++g_probe_rot & 1) != 0;
        const HostLoc occ = flip ? (it_candidate != HostLoc::FirstSpill ? it_candidate : it_rex_candidate)
                                 : (it_rex_candidate != HostLoc::FirstSpill ? it_rex_candidate : it_candidate);
        if (occ != HostLoc::FirstSpill) it_final = occ;
    }''', w + ' SelectARegister choice')
    # The loops that move a value to a free register instead of spilling it (absent before that optimization).
    loops = r.count('cand != HostLoc::RBP &&')
    r = r.replace('cand != HostLoc::RBP &&', '!ProbeExcluded(cand) && cand != HostLoc::RBP &&')
    write_if_changed(f'{tree}/ov/a64_emit_probe.cpp', a)
    write_if_changed(f'{tree}/ov/reg_alloc_probe.cpp', r)
    return loops


def build(tree, incs, with_chk, jobs):
    srcs = x64_sources(tree)
    if len(srcs) < 100:
        raise ToolError(f'{tree}: only {len(srcs)} sources found')
    flags = ('-std=c++20 -O1 -g1 -fno-rtti -w -MMD -MP -DARCHITECTURE_x86_64=1 -DXBYAK_STRICT_CHECK_MEM_REG_SIZE=0 '
             '-DXBYAK_OLD_DISP_CHECK=1 -DFMT_HEADER_ONLY=1 -DDYNARMIC_ENABLE_CPU_FEATURE_DETECTION=1 '
             + ' '.join(f'-I{i}' for i in incs) + f' -I{tree}/src -I{tree}/src/dynarmic/src -I{tree}/{DYN}/backend/x64')
    mk = ['CXX ?= g++', f'CXXFLAGS = {flags}', 'all: $(TARGETS)']
    objs = []

    def rule(obj, src):
        mk.append(f'obj/{obj}: {src} Makefile\n\t$(CXX) $(CXXFLAGS) -c $< -o $@')

    for s in srcs:
        o = s[len(DYN) + 1:].replace('/', '_')[:-4] + '.o'
        objs.append(f'obj/{o}')
        rule(o, s)
    rule('stubs.o', f'{TOOL}/stubs.cpp')
    rule('probe.o', f'{TOOL}/probe.cpp')
    rule('ov_reg_alloc_probe.o', 'ov/reg_alloc_probe.cpp')
    rule('ov_a64_emit_probe.o', 'ov/a64_emit_probe.cpp')
    mk.append(f'lib.a: {" ".join(objs)} obj/stubs.o\n\trm -f $@; ar rcs $@ $^')
    link = '$(CXX) -rdynamic $^ -lrt -lpthread -o $@'
    mk.append(f'probe: obj/probe.o lib.a\n\t{link}')
    # The instrumented objects come before the archive, so its own copies of the two files are never pulled in.
    mk.append(f'probe_chk: obj/probe.o obj/ov_reg_alloc_probe.o obj/ov_a64_emit_probe.o lib.a\n\t{link}')
    mk.append('-include obj/*.d')
    os.makedirs(f'{tree}/obj', exist_ok=True)
    write_if_changed(f'{tree}/Makefile', '\n'.join(mk) + '\n')
    targets = 'probe probe_chk' if with_chk else 'probe'
    with open(f'{tree}/build.log', 'w') as log:
        rc = subprocess.run(['make', '-C', tree, f'-j{jobs}', f'TARGETS={targets}', 'all'], stdout=log, stderr=subprocess.STDOUT).returncode
    if rc != 0:
        tail = [l for l in open(f'{tree}/build.log', errors='replace').read().split('\n') if 'error' in l.lower() or 'Error' in l][:20]
        raise ToolError(f'build failed, see {tree}/build.log\n  ' + '\n  '.join(tail))


def jit_keys(tree):
    """Key names and the default off list, from the tree's own header ([] and '' for a tree without it)."""
    p = f'{tree}/{DYN}/common/jit_opt_off.h'
    if not os.path.exists(p):
        return [], ''
    s = open(p).read()
    m = re.search(r'names\[\]\s*=\s*\{(.*?)\};', s, re.S)
    d = re.search(r'kDefaultOff\s*=\s*"([^"]*)"', s)
    keys = re.findall(r'"([a-z0-9_]+)"', m.group(1)) if m else []
    if not keys or not d:
        raise ToolError(f'{p}: could not read the key names or kDefaultOff; update tools/jit-oracle/jit_oracle.py')
    return keys, d.group(1)


# --- running ------------------------------------------------------------------------------------------------------
class Runner:
    def __init__(self, scratch):
        self.scratch = scratch

    def probe(self, binary, env_extra, first, count, tag, code=None, verbose=False, timeout=1800):
        env = dict(BASE_ENV)
        env.update(env_extra)
        if code:
            env['PROBE_CODE'] = code
        out, err = f'{self.scratch}/{tag}.out', f'{self.scratch}/{tag}.err'
        args = [binary, str(first), str(count)] + (['v'] if verbose else [])
        try:
            with open(out, 'w') as fo, open(err, 'w') as fe:
                rc = subprocess.run(args, env=env, stdout=fo, stderr=fe, timeout=timeout).returncode
        except subprocess.TimeoutExpired:
            rc = -999
        return rc, out, err

    def solo(self, binary, env_extra, seed, tag, code=None):
        rc, out, _ = self.probe(binary, env_extra, seed, 1, tag, code=code, timeout=120)
        return rc, parse(out).get(seed, (None, None))[0]


def parse(path):
    """seed -> (what must match: hash and exception count per run, fpsr per run)."""
    res = {}
    for line in open(path, errors='replace'):
        p = line.split()
        if len(p) < 2 or not p[0].isdigit():
            continue
        try:
            cells = [c.split('/') for c in p[1:]]
            res[int(p[0])] = (tuple(c[0] + '/' + c[2] for c in cells), tuple(c[1] for c in cells))
        except IndexError:
            continue
    return res


def disasm(words):
    live = [(i, w) for i, w in enumerate(words) if w != NOP]
    text = []
    if shutil.which('llvm-mc'):
        inp = '\n'.join(' '.join('0x%02x' % b for b in int(w, 16).to_bytes(4, 'little')) for _, w in live)
        try:
            r = subprocess.run(['llvm-mc', '--disassemble', '--triple=aarch64', '-mattr=+v8.2a,+neon,+fp-armv8'],
                               input=inp, capture_output=True, text=True, timeout=60)
            text = [l.strip() for l in r.stdout.split('\n') if l.strip() and not l.strip().startswith('.')]
        except (OSError, subprocess.SubprocessError):
            text = []
    if len(text) != len(live):
        text = ['(no llvm-mc)'] * len(live)
    return [f'{i:3d}: {w}  {t}' for (i, w), t in zip(live, text)]


def program_words(run, binary, env, seed, tag):
    _, out, _ = run.probe(binary, dict(env, PROBE_RUNS='1'), seed, 1, tag, verbose=True, timeout=120)
    return [m.group(1) for m in (re.match(r'^\s+\d+: ([0-9a-f]{8})$', l.rstrip('\n')) for l in open(out, errors='replace')) if m]


def reduce_case(run, ref, var, seed, tag, budget):
    """NOP out instructions, in shrinking chunks, while the variant still differs from the reference."""
    (ref_bin, ref_env), (var_bin, var_env) = ref, var
    words = program_words(run, ref_bin, ref_env, seed, tag + '_w')
    if not words:
        return None
    codefile = f'{run.scratch}/{tag}.hex'
    pool = ThreadPoolExecutor(2)

    def differs(c):
        open(codefile, 'w').write('\n'.join(c) + '\n')
        fa = pool.submit(run.solo, ref_bin, ref_env, seed, tag + '_ra', codefile)
        fb = pool.submit(run.solo, var_bin, var_env, seed, tag + '_rb', codefile)
        a, b = fa.result(), fb.result()
        return a[1] is not None and a != b

    try:
        if not differs(words):
            return None
        t0 = time.time()
        chunk = max(1, len(words) // 2)
        while time.time() - t0 < budget:
            changed = False
            i = 0
            while i < len(words) and time.time() - t0 < budget:
                idx = [j for j in range(i, min(i + chunk, len(words))) if words[j] != NOP]
                if idx:
                    t = words[:]
                    for j in idx:
                        t[j] = NOP
                    if differs(t):
                        words = t
                        changed = True
                i += chunk
            if chunk == 1 and not changed:
                break
            chunk = max(1, chunk // 2)
    finally:
        pool.shutdown()
    return words


def state_diff(run, ref, var, seed, tag, code=None):
    _, a, _ = run.probe(ref[0], ref[1], seed, 1, tag + '_va', code=code, verbose=True, timeout=120)
    _, b, _ = run.probe(var[0], var[1], seed, 1, tag + '_vb', code=code, verbose=True, timeout=120)
    la, lb = open(a, errors='replace').read().split('\n'), open(b, errors='replace').read().split('\n')
    pat = re.compile(r'^\s+(x\d+|v\d+|mem|slow) ')
    out = []
    for x, y in zip(la, lb):
        if x != y and ('run ' in x or pat.match(x) or pat.match(y)):
            out.append(f'ref: {x.strip()[:90]} | got: {y.strip()[:90]}')
        if len(out) >= 16:
            break
    return out


def triage(run, cand, ref_bin, ref_env, keys, default_off, budget, outdir, number):
    label, var_bin, var_env, mode_name, mode_env, seed = cand
    tag = f'tri_{label}_{seed}'
    ref = (ref_bin, {**mode_env, **ref_env})
    var = (var_bin, {**mode_env, **var_env})
    f = {'mode': mode_name, 'mode_env': mode_env, 'variant': label, 'variant_env': var_env, 'seed': seed}
    a = run.solo(*ref, seed, tag + '_a')
    b = run.solo(*var, seed, tag + '_b')
    f['reproduces_alone'] = a[1] is not None and a != b
    if f['reproduces_alone']:
        if keys and label != 'all_off':
            base = var_env.get('EDEN_JIT_OFF', default_off)
            base = '' if base == 'none' else base
            f['keys_that_fix'] = [k for k in keys
                                  if run.solo(var_bin, {**var[1], 'EDEN_JIT_OFF': ','.join(x for x in (base, k) if x)}, seed, tag + '_k') == a]
            f['all_off_matches_ref'] = run.solo(var_bin, {**var[1], 'EDEN_JIT_OFF': 'all'}, seed, tag + '_all') == a
        words = reduce_case(run, ref, var, seed, tag, budget)
        hexpath = None
        if words:
            f['reduced'] = disasm(words)
            f['reduced_count'] = len([w for w in words if w != NOP])
            hexpath = f'{outdir}/{number:02d}_{label}_{seed}.hex'
            open(hexpath, 'w').write('\n'.join(words) + '\n')
            f['hex'] = hexpath
        f['state_diff'] = state_diff(run, ref, var, seed, tag, code=hexpath)
    json.dump(f, open(f'{outdir}/{number:02d}_{label}_{seed}.json', 'w'), indent=1)
    return f


def describe_worktree():
    head = git('rev-parse', 'HEAD').decode().strip()
    dirty = [l for l in git('status', '--porcelain', '--', *EXPORTED).decode().split('\n') if l.strip()]
    return f'working tree at {head[:10]}' + (f' + {len(dirty)} uncommitted file(s) in src/dynarmic/src, src/common' if dirty else ' (clean)')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--ref', default=DEFAULT_REF, help='reference revision (default: the last commit before the JIT optimizations)')
    ap.add_argument('--test', default=None, help='revision under test (default: the working tree, uncommitted changes included)')
    ap.add_argument('--minutes', type=float, default=10, help='run rounds for this long; never fewer than one of each memory mode (default 10)')
    ap.add_argument('--batch', type=int, default=2000, help='programs per round (default 2000)')
    ap.add_argument('--seed', type=int, default=1, help='first seed (default 1; the same seeds give the same programs)')
    ap.add_argument('--triage', type=int, default=3, help='how many differences to bisect over EDEN_JIT_OFF keys and reduce (default 3)')
    ap.add_argument('--reduce-seconds', type=int, default=120, help='time limit of each reduction (default 120)')
    ap.add_argument('--no-instrument', action='store_true', help='skip the instrumented allocator (when its anchors no longer apply)')
    ap.add_argument('--work', default=os.environ.get('JIT_ORACLE_WORK') or os.path.expanduser('~/.cache/vibeden-jit-oracle'),
                    help='build and cache folder (default ~/.cache/vibeden-jit-oracle, or JIT_ORACLE_WORK)')
    ap.add_argument('--deps', default=None, help='folder with fmt/ and xbyak/ headers, instead of downloading them')
    ap.add_argument('--jobs', type=int, default=os.cpu_count() or 4)
    args = ap.parse_args()
    if sys.platform != 'linux' or os.uname().machine != 'x86_64':
        raise ToolError('Linux x86-64 only (the probe builds the x64 backend with the POSIX exception handler)')
    for tool in ('g++', 'make', 'ar', 'curl'):
        if not shutil.which(tool):
            raise ToolError(f'{tool} not found')
    work = os.path.abspath(args.work)
    os.makedirs(work, exist_ok=True)
    incs = fetch_deps(work, args.deps)

    ref_sha = resolve(args.ref)
    ref_tree = f'{work}/trees/rev-{ref_sha[:12]}'
    say(f'reference {ref_sha[:10]}: exporting and building (first time: several minutes)')
    export(ref_tree, files_of_rev(ref_sha))
    build(ref_tree, incs, False, args.jobs)
    if args.test:
        test_sha = resolve(args.test)
        test_tree, test_desc = f'{work}/trees/rev-{test_sha[:12]}', f'revision {test_sha[:10]}'
        files = files_of_rev(test_sha)
    else:
        test_tree, test_desc = f'{work}/trees/worktree', describe_worktree()
        files = files_of_worktree()
    say(f'under test: {test_desc}: exporting and building')
    changed = export(test_tree, files)
    loops = None if args.no_instrument else instrument(test_tree)
    build(test_tree, incs, not args.no_instrument, args.jobs)
    keys, default_off = jit_keys(test_tree)
    say(f'built ({changed} file(s) changed in the tree under test since its last export); EDEN_JIT_OFF keys: {len(keys)}, '
        f'default off: {default_off or "-"}; small pool applied to {loops} move-instead-of-spill loop(s)')

    stamp = time.strftime('%Y%m%d-%H%M%S')
    outdir = f'{work}/findings/{stamp}'
    scratch = f'{work}/scratch'
    shutil.rmtree(scratch, ignore_errors=True)
    os.makedirs(scratch)
    os.makedirs(outdir)
    run = Runner(scratch)
    ref_bin, test_bin, chk_bin = f'{ref_tree}/probe', f'{test_tree}/probe', f'{test_tree}/probe_chk'
    ref_env = {'EDEN_JIT_OFF': 'all'}  # ignored by a reference that predates the keys
    rng = random.Random(args.seed)
    stats = {}
    labels = []
    candidates = []
    alloc_sites = {}
    crashes = []
    tool_errors = []
    fpsr_only = 0
    seed = args.seed
    rounds = 0
    t_start = time.time()
    while rounds < len(MODES) or time.time() - t_start < args.minutes * 60:
        mode_name, mode_env = MODES[rounds % len(MODES)]
        variants = []
        if keys:
            rand_off = ','.join(sorted(rng.sample(keys, rng.randint(1, min(4, len(keys))))))
            variants += [('all_on', test_bin, {'EDEN_JIT_OFF': 'none'}), ('default', test_bin, {}),
                         ('all_off', test_bin, {'EDEN_JIT_OFF': 'all'}), ('random_off', test_bin, {'EDEN_JIT_OFF': rand_off})]
        else:
            rand_off = '-'
            variants += [('default', test_bin, {})]
        if not args.no_instrument:
            on = {'EDEN_JIT_OFF': 'none'} if keys else {}
            stress = dict(on, PROBE_STRESS='1')
            if (rounds // len(MODES)) % 2:
                stress['PROBE_FEWREGS'] = '1'
            variants += [('stress', chk_bin, stress), ('small_pool', chk_bin, dict(on, PROBE_FEWREGS='1'))]
        labels = [v[0] for v in variants]
        jobs = [('ref', ref_bin, ref_env)] + variants
        t0 = time.time()
        with ThreadPoolExecutor(args.jobs) as ex:
            results = list(ex.map(lambda j: run.probe(j[1], {**mode_env, **j[2]}, seed, args.batch, f'round_{j[0]}'), jobs))
        ref_rc, ref_out, ref_err = results[0]
        ref = parse(ref_out)
        m = stats.setdefault(mode_name, {'programs': 0, 'diffs': {}})
        dead = sum(1 for v in ref.values() if any(c.startswith(DEAD) for c in v[0]))
        # A reference that ran nothing would agree with a variant that ran nothing.
        if ref_rc != 0 or len(ref) != args.batch or dead * 20 > args.batch or len(set(v[0] for v in ref.values())) * 2 < args.batch:
            keep = f'{outdir}/reference_failure_{seed}.err'
            shutil.copyfile(ref_err, keep)
            tool_errors.append(f'reference failed in {mode_name} at seed {seed} (rc {ref_rc}, {len(ref)}/{args.batch} lines, {dead} unfinished): {keep}')
            say(tool_errors[-1])
            seed += args.batch
            rounds += 1
            continue
        m['programs'] += args.batch
        summary = []
        for (label, binary, env), (rc, out, err) in zip(variants, results[1:]):
            got = parse(out)
            bad = sorted(s for s in ref if s in got and got[s][0] != ref[s][0])
            if label == 'all_on' or not keys and label == 'default':
                fpsr_only += sum(1 for s in ref if s in got and got[s][0] == ref[s][0] and got[s][1] != ref[s][1])
            m['diffs'][label] = m['diffs'].get(label, 0) + len(bad)
            summary.append(f'{label}={len(bad)}')
            candidates += [(label, binary, env, mode_name, mode_env, s) for s in bad[:2]]
            if rc != 0 or len(got) != args.batch:
                missing = sorted(s for s in ref if s not in got)
                keep = f'{outdir}/crash_{label}_{seed}.err'
                shutil.copyfile(err, keep)
                crashes.append(f'{label} in {mode_name}: rc {rc}, first seed without a result {missing[0] if missing else "-"}, '
                               f'env {env}: {keep}')
                say('CRASH ' + crashes[-1])
            for l in open(err, errors='replace'):
                if l.startswith('ALLOC-AFTER-JUMP'):
                    site = l.split('op=')[1].split()[0]
                    if site not in alloc_sites:
                        alloc_sites[site] = f'{outdir}/alloc_after_jump_{site}.err'
                        shutil.copyfile(err, alloc_sites[site])
                        say(f'ALLOC-AFTER-JUMP in the emitter of {site}')
        rounds += 1
        say(f'round {rounds} {mode_name} seeds {seed}..{seed + args.batch - 1} in {time.time() - t0:.0f}s: ' + ' '.join(summary) + f' random_off={rand_off}')
        seed += args.batch

    # Triage a few differences, one per variant first, never the same seed twice.
    chosen = []
    seen = set()
    while len(chosen) < args.triage:
        before = len(chosen)
        for label in TRIAGE_ORDER:
            c = next((c for c in candidates if c[0] == label and c[5] not in seen), None)
            if c and len(chosen) < args.triage:
                chosen.append(c)
                seen.add(c[5])
        if len(chosen) == before:
            break
    findings = []
    for n, c in enumerate(chosen, 1):
        say(f'triage {n}/{len(chosen)}: {c[0]} {c[3]} seed {c[5]}')
        findings.append(triage(run, c, ref_bin, ref_env, keys, default_off, args.reduce_seconds, outdir, n))

    total = sum(m['programs'] for m in stats.values())
    diffs = sum(sum(m['diffs'].values()) for m in stats.values())
    print()
    print(f'reference: {ref_sha[:10]} (EDEN_JIT_OFF=all); under test: {test_desc}')
    print(f'{total} programs x 3 runs, seeds {args.seed}..{seed - 1}, {rounds} rounds, {(time.time() - t_start) / 60:.1f} min')
    print(f'instrumented allocator: {"skipped (--no-instrument)" if args.no_instrument else "on (stress, small_pool)"}')
    print()
    print('differences from the reference, by memory mode and variant:')
    print('  ' + 'mode'.ljust(18) + 'programs'.rjust(9) + ''.join(l.rjust(12) for l in labels))
    for name, _ in MODES:
        if name in stats:
            m = stats[name]
            print('  ' + name.ljust(18) + str(m['programs']).rjust(9) + ''.join(str(m['diffs'].get(l, 0)).rjust(12) for l in labels))
    print(f'crashes: {len(crashes)}')
    for c in crashes:
        print('  ' + c)
    print(f'allocations after an emitted jump: {len(alloc_sites)}')
    for site, path in sorted(alloc_sites.items()):
        print(f'  emitter of {site}: stack in {path}')
    print(f'FPSR-only differences (not compared, they vary with process history): {fpsr_only}')
    for f in findings:
        print()
        print(f'{f["variant"]} {f["mode"]} seed {f["seed"]}: reproduces alone={f["reproduces_alone"]}, keys that fix it={f.get("keys_that_fix")}, '
              f'all off matches the reference={f.get("all_off_matches_ref")}, reduced to {f.get("reduced_count")} instruction(s)')
        for l in (f.get('reduced') or [])[:20]:
            print('    ' + l)
        for l in (f.get('state_diff') or [])[:6]:
            print('    ' + l)
    print()
    print('not covered: pinned registers (Windows only), defects equal in both trees, FPSR')
    if diffs or crashes or alloc_sites:
        print(f'details: {outdir}')
    for e in tool_errors:
        print('TOOL ERROR: ' + e)
    if tool_errors and not (diffs or crashes or alloc_sites):
        return 2
    if diffs or crashes or alloc_sites:
        print('RESULT: FAIL')
        return 1
    print('RESULT: no difference found')
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except ToolError as e:
        print(f'jit_oracle: {e}', file=sys.stderr)
        sys.exit(2)

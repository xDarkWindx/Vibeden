#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests of pipeline_cache.py on a synthetic cache (python3 -I tools/dumps/test_pipeline_cache.py; exit 0 and "ok").

The cache is built here byte by byte as GenericEnvironment::Serialize and SerializePipeline write it (compute,
vertex+fragment, task+mesh+fragment and geometry entries, a native block, a program in two pipelines with other
constant buffer words). What they hold: every entry and program is read with its stage, hash and environment; the .ash
is the code past the initial offset (0x50 for graphics and for compute code that ends with the native address map,
0 otherwise) with DumpImpl's padding; the .env is ShaderDumpEnv::Format's text (zero printed without a base, words
sorted by bank and offset); the last variant gets the plain name and --variants writes the others; the manifest is
matched under the cache's title; a truncated file, trailing bytes, an unknown stage, a count of environments that does
not match the key, a hash with two codes, another magic and another version are reported and fail. Docs:
docs/dumps/README.md, "Caches de pipelines"; docs/native-shader-gaps.md S16.33.
"""
import contextlib
import importlib.util
import io
import lzma
import os
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('pipeline_cache', os.path.join(HERE, 'pipeline_cache.py'))
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)

MAP_MAGIC = 0x50414d4e4544454e


def env_bytes(stage, code, cbufs=(), start=0x20, local=0x40, bound=2, header=None, mesh=None, gp=None,
              workgroup=(64, 1, 1), shared=0x1000, native=None, types=((7, 1),)):
    out = struct.pack('<6Q', len(code), len(types), 1, len(cbufs), 1, 0)
    out += struct.pack('<7I', local, bound, start, start, start + len(code) - 8, 1, stage)
    out += code
    out += b''.join(struct.pack('<II', k, v) for k, v in types)
    out += struct.pack('<II', 7, 3)  # one pixel format
    out += b''.join(struct.pack('<QI', (bank << 32) | offset, value) for bank, offset, value in cbufs)
    out += struct.pack('<QB', 0x10, 1)  # one storage pointer type
    if stage == 5:
        out += struct.pack('<4I', *workgroup, shared)
    else:
        out += struct.pack('<20I', *(header or range(20)))
        if stage == 3:
            out += struct.pack('<8I', *(gp or range(8)))
        if stage in (7, 8):
            out += struct.pack('<3I', *(mesh or (1, 2, 3))) + struct.pack('<20I', *range(100, 120))
    if native is None:
        out += struct.pack('<Q', 0)
    else:
        out += struct.pack('<QQI', len(native) // 16, 0xabc, 0x50) + native
        out += struct.pack('<Q', 2) + struct.pack('<2I', 4, 8)
        out += struct.pack('<Q', 1) + struct.pack('<IQ', 3, 2) + struct.pack('<2I', 5, 6)
    return out


def graphics_key(slots):
    return struct.pack('<6Q', *slots) + bytes(1008)


def entry(envs, key):
    return struct.pack('<I', len(envs)) + b''.join(envs) + key


def words(*values):
    return b''.join(struct.pack('<Q', v) for v in values)


CS_CODE = words(*range(1, 11), 0, 1, MAP_MAGIC)  # ends with the native address map: initial offset 0x50
VS_CODE = words(*range(20, 36))
FS_CODE = words(*range(40, 55))
GS_CODE = words(*range(60, 76))
TS_CODE = words(*range(80, 96))
MS_CODE = words(*range(100, 116))
PLAIN_CS = words(*range(1, 6))  # no address map: initial offset 0


def cache(version=39, extra=b''):
    body = b'yuzucach' + struct.pack('<I', version)
    body += entry([env_bytes(5, CS_CODE, cbufs=[(1, 0x10, 0xdead), (0, 0x8, 0)], native=bytes(32))],
                  struct.pack('<QI3I', 0xc5, 0x1000, 64, 1, 1))
    body += entry([env_bytes(0, VS_CODE, bound=0), env_bytes(4, FS_CODE, cbufs=[(2, 0x20, 5)])],
                  graphics_key([0, 0x75, 0, 0, 0, 0xf5]))
    body += entry([env_bytes(7, TS_CODE), env_bytes(8, MS_CODE), env_bytes(4, FS_CODE, cbufs=[(2, 0x20, 9)])],
                  graphics_key([0, 0x7a, 0x8b, 0, 0, 0xf5]))
    body += entry([env_bytes(0, VS_CODE, bound=0), env_bytes(3, GS_CODE), env_bytes(4, FS_CODE, cbufs=[(2, 0x20, 5)])],
                  graphics_key([0, 0x75, 0, 0, 0x65, 0xf5]))
    body += entry([env_bytes(5, PLAIN_CS)], struct.pack('<QI3I', 0xc6, 0, 64, 1, 1))
    return body + extra


def run(args):
    argv = sys.argv
    sys.argv = ['pipeline_cache.py', *args]
    try:
        with contextlib.redirect_stdout(io.StringIO()) as out:
            code = tool.main()
    finally:
        sys.argv = argv
    return code, out.getvalue()


def main():
    with tempfile.TemporaryDirectory() as directory:
        path = os.path.join(directory, '04007ef01f8ae000-vulkan.bin.xz')
        with open(path, 'wb') as file:
            file.write(lzma.compress(cache()))
        version, entries, problems = tool.load(path)
        assert version == 39 and problems == [], problems
        assert [tool.stage_set(e) for e in entries] == ['cs', 'vs+fs', 'ts+ms+fs', 'vs+gs+fs', 'cs']
        assert [h for h, _ in entries[2]['programs']] == [0x7a, 0x8b, 0xf5], 'hashes in slot order'
        assert entries[0]['envs'][0]['native_count'] == 2 and entries[0]['envs'][0]['native_tables'] == 1
        code, out = run(['list', path, '--tsv'])
        assert code == 0 and out.count('\n') == 1 + 10, out
        assert '00000000000000f5\tfs' in out

        manifest = os.path.join(directory, 'manifest.tsv')
        with open(manifest, 'w') as file:
            file.write('04007ef01f8ae000_00000000000000f5_fs.ash\tx\t1\to\n'
                       '0400486024dec000_0000000000000075_vs.ash\tx\t1\to\n')  # another title: not a match
        code, out = run(['summary', path, '--manifest', manifest])
        assert code == 0, out
        assert 'entries 5: graphics 3, compute 2' in out, out
        assert 'unique programs 7 (with a native block 1): cs 2, fs 1, gs 1, ms 1, ts 1, vs 1' in out, out
        assert 'in the zip manifest under 04007ef01f8ae000 1: fs 1' in out, out
        assert 'not in the zip manifest under 04007ef01f8ae000 6:' in out, out
        assert 'with more than one .env (other constant buffer words read in another pipeline) 1, up to 2' in out, out

        outdir = os.path.join(directory, 'out')
        code, out = run(['extract', path, outdir])
        assert code == 0, out
        prefix = os.path.join(outdir, '04007ef01f8ae000-cachev39_')
        with open(prefix + '00000000000000c5_cs.ash', 'rb') as file:
            ash = file.read()
        body = CS_CODE[0x50:]
        assert ash == body + bytes(8 + (32 - (len(body) + 8) % 32) % 32), 'compute with the map starts at 0x50'
        with open(prefix + '00000000000000c6_cs.ash', 'rb') as file:
            assert file.read()[:len(PLAIN_CS)] == PLAIN_CS, 'compute without the map starts at 0'
        with open(prefix + '00000000000000c5_cs.env') as file:
            assert file.read() == ('vibeden-shader-env 1\nstart_address 0x20\ninitial_offset 0x50\n'
                                   'local_memory_size 0x40\nshared_memory_size 0x1000\nworkgroup_size 64 1 1\n'
                                   'texture_bound 2\nstage 5\ncbuf 0 0x8 0\ncbuf 1 0x10 0xdead\nend\n')
        with open(prefix + '00000000000000c6_cs.env') as file:
            assert 'initial_offset 0\n' in file.read()
        with open(prefix + '000000000000008b_ms.env') as file:
            text = file.read()
        assert 'header 0 0x1 0x2' in text and 'mesh_registers 0x1 0x2 0x3\n' in text, text
        assert 'mesh_primitive_header 0x64 0x65' in text and text.index('mesh_registers') > text.index('header')
        with open(prefix + '0000000000000075_vs.ash', 'rb') as file:
            assert file.read().startswith(VS_CODE[0x50:]), 'graphics starts past the header'
        with open(prefix + '00000000000000f5_fs.env') as file:
            assert 'cbuf 2 0x20 0x5\n' in file.read(), 'the last variant in the file under the plain name'
        assert not os.path.exists(os.path.join(outdir, '04007ef01f8ae000-cachev39-v1_00000000000000f5_fs.env'))
        code, out = run(['extract', path, outdir, '--variants'])
        with open(os.path.join(outdir, '04007ef01f8ae000-cachev39-v1_00000000000000f5_fs.env')) as file:
            assert 'cbuf 2 0x20 0x9\n' in file.read(), 'the other variant with --variants'
        code, out = run(['extract', path, os.path.join(directory, 'one'), '--hash', '75', '--hash', 'ff'])
        assert code == 1 and 'hash 00000000000000ff is not in the cache' in out, out
        assert sorted(os.listdir(os.path.join(directory, 'one'))) == [
            '04007ef01f8ae000-cachev39_0000000000000075_vs.ash', '04007ef01f8ae000-cachev39_0000000000000075_vs.env']

        # Damage: each is reported and fails.
        good = cache()
        cases = {
            'truncated': good[:-5],
            'trailing': good + b'\x01\x00',
            'unknown stage': good.replace(struct.pack('<7I', 0x40, 0, 0x20, 0x20, 0x20 + len(VS_CODE) - 8, 1, 0),
                                          struct.pack('<7I', 0x40, 0, 0x20, 0x20, 0x20 + len(VS_CODE) - 8, 1, 9), 1),
            'count': good.replace(graphics_key([0, 0x75, 0, 0, 0, 0xf5]), graphics_key([0, 0x75, 0, 0, 0x99, 0xf5])),
            'two codes': cache().replace(entry([env_bytes(5, PLAIN_CS)], struct.pack('<QI3I', 0xc6, 0, 64, 1, 1)),
                                         entry([env_bytes(5, PLAIN_CS)], struct.pack('<QI3I', 0xc5, 0, 64, 1, 1))),
        }
        for name, data in cases.items():
            assert data != good, name
            damaged = os.path.join(directory, '04007ef01f8ae000-damaged.bin')
            with open(damaged, 'wb') as file:
                file.write(data)
            code, out = run(['summary', damaged, '--manifest', manifest])
            assert code == 1 and 'PROBLEM' in out, (name, out)
        for name, data in {'magic': b'yuzucacX' + good[8:], 'version': cache(version=38)}.items():
            damaged = os.path.join(directory, 'other.bin')
            with open(damaged, 'wb') as file:
                file.write(data)
            code, out = run(['list', damaged])
            assert code == 1 and 'PROBLEM' in out, (name, out)
    print('ok')
    return 0


if __name__ == '__main__':
    sys.exit(main())

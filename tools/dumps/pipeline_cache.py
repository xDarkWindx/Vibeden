#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Reader of the emulator's pipeline cache, vulkan.bin (docs/dumps/README.md, "Caches de pipelines"; S16.33).

  python3 -I tools/dumps/pipeline_cache.py list <file> [--tsv]                one line per program of every entry
  python3 -I tools/dumps/pipeline_cache.py summary <file> [--manifest M]      totals, stages, programs not in the zip
  python3 -I tools/dumps/pipeline_cache.py extract <file> <outdir> [--hash H ...] [--variants]   as .ash and .env

<file> is the cache as the emulator writes it (user/shader/<title>/vulkan.bin) or xz-compressed (.xz). Layout, as
SerializePipeline, GenericEnvironment::Serialize and the PipelineCache key types write it (shader_environment.cpp,
vk_pipeline_cache.h, vk_graphics_pipeline.h): magic "yuzucach", u32 version; then entries until the end of the file:
u32 number of environments, the environments, and the key, ComputePipelineCacheKey (24 bytes) when the first
environment is a compute program (LoadPipelines), else GraphicsPipelineCacheKey (six u64 program hashes in the slots
VertexA, VertexB, TessellationInit, Tessellation, Geometry, Pixel, then FixedPipelineState: 1056 bytes). The layout is
the same in versions 39 to 43 (the files that define it did not change between 8a93fa6 and 0332423..ce0fdb49: the
version rose for lowering output, not layout); another version is refused. The program hash of a key slot is the
hash that names the dumps (DumpImpl: <title>_<hash>_<stage>.ash), so the zip manifest is matched by hash and stage.
The FixedPipelineState part of a graphics key is printed as its size and sha256, not decoded (bit fields whose layout
this tool does not replicate).

`extract` writes each program as FileEnvironment::Dump writes a cached program: the .ash is the cached code from the
environment's initial offset (0x50 for a graphics program and for a compute program whose code ends with the native
address map, else 0; FileEnvironment::Deserialize), plus the zero padding of DumpImpl; the .env is
ShaderDumpEnv::Format of MakeDumpEnv and AddGraphicsDumpState (start address, initial offset, local memory, shared
memory and workgroup of a compute program, texture bound, every cached constant buffer word, the stage, the program
header and the mesh state). Nothing is invented: every value comes from the cache. The files are named
<title>-cachev<version>_<hash>_<stage>.ash/.env (title from the cache file name), so that they are never mistaken
for dumps: THE CODE IN A CACHE IS THE PROGRAM AFTER THE NATIVE LOWERING OF THE BUILD THAT WROTE IT
(docs/native-shader-gaps.md S15.73); a version 39 cache predates the M15 fix (and M16, M17, M18), so its lowered
programs are not what the current lowering emits. The cache also keeps each native program's Ampere code (the native
block), which `list` counts.

A program is cached once per pipeline it is part of, and the constant buffer words it read (and its texture types and
pixel formats, which the .env does not carry) may differ between those pipelines: those are variants of one program.
`extract` writes, under the plain name, the .env of the variant that appears last in the file (DumpImpl overwrites a
program's dump at every pipeline built, so a dumping session that built them in file order leaves that one), and with
--variants every other distinct .env too, as <title>-cachev<version>-v<n>_<hash>_<stage>; `summary` counts them.

A truncated entry, trailing bytes, an unknown stage, an environment count that does not match the key's hashes, or a
hash cached with two different contents is a PROBLEM line and the exit status is 1; nothing is skipped quietly. Cache
contents are data: this script reads bytes and never runs or interprets them.
"""
import argparse
import collections
import hashlib
import lzma
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
MANIFEST = os.path.normpath(os.path.join(HERE, '..', '..', 'docs', 'dumps', 'shaders.manifest.tsv'))
MAGIC = b'yuzucach'
VERSIONS = range(39, 44)  # layout verified identical for these (see the docstring)
COMPUTE_KEY_SIZE = 8 + 4 + 12
GRAPHICS_KEY_SIZE = 6 * 8 + 1008  # unique_hashes + sizeof(FixedPipelineState)
PROGRAM_HEADER_SIZE = 0x50
MAX_NATIVE = 65536  # ProgramCaptureState::MaximumInstructions, the bound Deserialize checks
NATIVE_ADDRESS_MAP_MAGIC = 0x50414d4e4544454e
INST_SIZE = 8
# Shader::Stage (stage.h) and the file prefixes of StageToPrefix.
STAGES = {0: 'vs', 1: 'tc', 2: 'te', 3: 'gs', 4: 'fs', 5: 'cs', 6: 'va', 7: 'ts', 8: 'ms'}
COMPUTE, GEOMETRY, TASK, MESH = 5, 3, 7, 8


class CacheError(Exception):
    pass


class Reader:
    def __init__(self, data, offset=0):
        self.data, self.pos = data, offset

    def take(self, size, what):
        if size < 0 or self.pos + size > len(self.data):
            raise CacheError(f'truncated at {self.pos:#x}: {what} needs {size} bytes, {len(self.data) - self.pos} left')
        chunk = self.data[self.pos:self.pos + size]
        self.pos += size
        return chunk

    def u8(self, what):
        return self.take(1, what)[0]

    def u32(self, what):
        return struct.unpack('<I', self.take(4, what))[0]

    def u64(self, what):
        return struct.unpack('<Q', self.take(8, what))[0]

    def u32s(self, count, what):
        return list(struct.unpack(f'<{count}I', self.take(4 * count, what)))


def read_env(r):
    """One environment, as FileEnvironment::Deserialize reads it."""
    start = r.pos
    counts = [r.u64(name) for name in ('code size', 'texture types', 'pixel formats', 'cbuf values',
                                       'storage pointer types', 'cbuf replacements')]
    code_size, n_types, n_formats, n_cbufs, n_pointers, n_replacements = counts
    env = {'offset': start}
    for name in ('local_memory_size', 'texture_bound', 'start_address', 'read_lowest', 'read_highest',
                 'viewport_transform_state', 'stage'):
        env[name] = r.u32(name)
    if env['stage'] not in STAGES:
        raise CacheError(f'environment at {start:#x}: unknown stage {env["stage"]}')
    if code_size > len(r.data):
        raise CacheError(f'environment at {start:#x}: code size {code_size} past the file')
    code = r.take(code_size, 'code')
    # Deserialize resizes the code to whole instructions; the tail of a partial one reads zero.
    env['code'] = code + bytes((-len(code)) % INST_SIZE)
    env['texture_types'] = [r.u32s(2, 'texture type') for _ in range(n_types)]
    env['texture_pixel_formats'] = [r.u32s(2, 'pixel format') for _ in range(n_formats)]
    env['cbuf_values'] = [(r.u64('cbuf key'), r.u32('cbuf value')) for _ in range(n_cbufs)]
    env['storage_pointer_types'] = [(r.u64('pointer key'), r.u8('pointer type')) for _ in range(n_pointers)]
    env['cbuf_replacements'] = [(r.u64('replacement key'), r.u32('replacement')) for _ in range(n_replacements)]
    env['workgroup_size'] = [0, 0, 0]
    env['shared_memory_size'] = 0
    env['header'] = env['gp_passthrough_mask'] = env['mesh_registers'] = env['mesh_primitive_header'] = None
    if env['stage'] == COMPUTE:
        env['workgroup_size'] = r.u32s(3, 'workgroup size')
        env['shared_memory_size'] = r.u32('shared memory size')
        env['initial_offset'] = PROGRAM_HEADER_SIZE if has_native_address_map(env['code']) else 0
    else:
        env['header'] = r.u32s(20, 'program header')
        env['initial_offset'] = PROGRAM_HEADER_SIZE
        if env['stage'] == GEOMETRY:
            env['gp_passthrough_mask'] = r.u32s(8, 'passthrough mask')
        if env['stage'] in (TASK, MESH):
            env['mesh_registers'] = r.u32s(3, 'mesh registers')
            env['mesh_primitive_header'] = r.u32s(20, 'mesh primitive header')
    native_count = r.u64('native count')
    env['native_count'] = native_count
    env['salt'] = None
    env['native_targets'] = env['native_tables'] = 0
    if native_count:
        if native_count > MAX_NATIVE:
            raise CacheError(f'environment at {start:#x}: native program of {native_count} instructions')
        env['salt'] = r.u64('salt')
        env['native_source_header_size'] = r.u32('native header size')
        r.take(native_count * 16, 'native program')
        targets = r.u64('native targets')
        if targets > MAX_NATIVE:
            raise CacheError(f'environment at {start:#x}: {targets} native targets')
        r.take(targets * 4, 'native targets')
        tables = r.u64('native tables')
        if tables > MAX_NATIVE:
            raise CacheError(f'environment at {start:#x}: {tables} native tables')
        for _ in range(tables):
            r.u32('table branch')
            count = r.u64('table size')
            if count > MAX_NATIVE:
                raise CacheError(f'environment at {start:#x}: native table of {count} targets')
            r.take(count * 4, 'table targets')
        env['native_targets'], env['native_tables'] = targets, tables
    env['bytes'] = r.data[start:r.pos]
    return env


def has_native_address_map(code):
    return len(code) >= 16 and struct.unpack('<Q', code[-8:])[0] == NATIVE_ADDRESS_MAP_MAGIC


def read_cache(data):
    """(version, entries, problems). Stops at the first damaged entry: the rest of the file cannot be framed."""
    if data[:6] == b'\xfd7zXZ\x00':
        data = lzma.decompress(data)
    r = Reader(data)
    magic = r.take(8, 'magic')
    if magic != MAGIC:
        raise CacheError(f'magic {magic!r} is not {MAGIC!r}')
    version = r.u32('version')
    if version not in VERSIONS:
        raise CacheError(f'version {version}: the layout is verified for {VERSIONS.start}..{VERSIONS.stop - 1} only')
    entries, problems = [], []
    while r.pos < len(data):
        start = r.pos
        try:
            count = r.u32('environment count')
            if not 1 <= count <= 5:
                raise CacheError(f'entry at {start:#x}: {count} environments')
            envs = [read_env(r) for _ in range(count)]
            compute = envs[0]['stage'] == COMPUTE
            key = r.take(COMPUTE_KEY_SIZE if compute else GRAPHICS_KEY_SIZE, 'key')
        except CacheError as error:
            problems.append(f'entry {len(entries)} at {start:#x}: {error}; {len(data) - start} bytes not read')
            break
        entry = {'index': len(entries), 'offset': start, 'compute': compute, 'envs': envs, 'key': key}
        if compute:
            hashes = [(None, struct.unpack('<Q', key[:8])[0])]
            if count != 1:
                problems.append(f'entry {entry["index"]}: compute key with {count} environments')
        else:
            slots = struct.unpack('<6Q', key[:48])
            hashes = [(slot, value) for slot, value in enumerate(slots) if value]
            if len(hashes) != count:
                problems.append(f'entry {entry["index"]}: {len(hashes)} program hashes, {count} environments')
            if any(env['stage'] == COMPUTE for env in envs):
                problems.append(f'entry {entry["index"]}: a compute environment in a graphics entry')
        entry['programs'] = [(h, env) for (_, h), env in zip(hashes, envs)]
        entries.append(entry)
    return version, entries, problems


def load(path):
    with open(path, 'rb') as file:
        return read_cache(file.read())


def stage_set(entry):
    return '+'.join(STAGES[env['stage']] for env in entry['envs'])


def key_digest(entry):
    return hashlib.sha256(entry['key']).hexdigest()


def program_row(entry, program_hash, env):
    return {
        'entry': entry['index'],
        'kind': 'compute' if entry['compute'] else 'graphics',
        'stages': stage_set(entry),
        'hash': f'{program_hash:016x}',
        'stage': STAGES[env['stage']],
        'code_size': len(env['code']),
        'start_address': f'{env["start_address"]:#x}',
        'initial_offset': f'{env["initial_offset"]:#x}',
        'local_memory': env['local_memory_size'],
        'shared_memory': env['shared_memory_size'],
        'workgroup': ','.join(map(str, env['workgroup_size'])),
        'texture_bound': env['texture_bound'],
        'cbuf_values': len(env['cbuf_values']),
        'texture_types': len(env['texture_types']),
        'pixel_formats': len(env['texture_pixel_formats']),
        'storage_pointer_types': len(env['storage_pointer_types']),
        'cbuf_replacements': len(env['cbuf_replacements']),
        'native_instructions': env['native_count'],
        'salt': f'{env["salt"]:#x}' if env['salt'] is not None else '-',
        'key_bytes': len(entry['key']),
        'key_sha256': key_digest(entry)[:16],
    }


def unique_programs(entries):
    """{(hash, stage): [env of every entry that holds it, in file order]}, and the programs cached with two different
    codes or fixed environment fields (a problem: the hash names the code). The constant buffer words, texture types
    and pixel formats a program read may differ between the pipelines it is part of: those are variants, not conflicts."""
    programs, conflicts = collections.defaultdict(list), set()
    for entry in entries:
        for program_hash, env in entry['programs']:
            name = (program_hash, env['stage'])
            if programs[name] and fixed_part(programs[name][0]) != fixed_part(env):
                conflicts.add(name)
            programs[name].append(env)
    return programs, conflicts


def fixed_part(env):
    return tuple(env[field] if not isinstance(env[field], list) else tuple(env[field]) for field in (
        'code', 'stage', 'start_address', 'initial_offset', 'local_memory_size', 'shared_memory_size', 'workgroup_size',
        'texture_bound', 'header', 'mesh_registers', 'mesh_primitive_header', 'gp_passthrough_mask', 'native_count'))


def env_variants(envs):
    """The distinct .env texts of a program, in the order of their last appearance in the file (DumpImpl overwrites
    the dump of a program at each pipeline built, so a dumping session that built them in file order would leave the
    last one on disk)."""
    texts = [dump_env_text(env) for env in envs]
    order = []
    for text in reversed(texts):
        if text not in order:
            order.append(text)
    return list(reversed(order))


def read_manifest(path):
    names = set()
    if path and os.path.exists(path):
        with open(path, encoding='utf-8') as file:
            for line in file:
                match = re.match(r'([0-9a-f]{16})_([0-9a-f]{16})_([a-z]{2})\.ash\t', line)
                if match:
                    names.add((match.group(1), int(match.group(2), 16), match.group(3)))
    return names


def report_problems(problems):
    for problem in problems:
        print(f'PROBLEM {problem}')
    return 1 if problems else 0


def command_list(args):
    version, entries, problems = load(args.file)
    rows = [program_row(entry, h, env) for entry in entries for h, env in entry['programs']]
    if args.tsv:
        columns = list(rows[0]) if rows else []
        print('\t'.join(columns))
        for row in rows:
            print('\t'.join(str(row[column]) for column in columns))
    else:
        print(f'{os.path.basename(args.file)}: magic yuzucach, version {version}, {len(entries)} entries')
        for row in rows:
            print(' '.join(f'{name}={value}' for name, value in row.items()))
    return report_problems(problems)


def command_summary(args):
    version, entries, problems = load(args.file)
    programs, conflicts = unique_programs(entries)
    problems += [f'program {h:016x}_{STAGES[s]} cached with two different codes or fixed environment fields'
                 for h, s in sorted(conflicts)]
    manifest = read_manifest(args.manifest)
    title = title_of(args.file)
    compute = sum(entry['compute'] for entry in entries)
    print(f'{os.path.basename(args.file)}: magic yuzucach, version {version}')
    print(f'entries {len(entries)}: graphics {len(entries) - compute}, compute {compute}')
    print(f'distinct keys {len({entry["key"] for entry in entries})}')
    by_stage = collections.Counter(STAGES[s] for _, s in programs)
    native = sum(1 for envs in programs.values() if envs[0]['native_count'])
    print(f'unique programs {len(programs)} (with a native block {native}): ' +
          ', '.join(f'{stage} {count}' for stage, count in sorted(by_stage.items())))
    salts = collections.Counter(f'{envs[0]["salt"]:#x}' for envs in programs.values() if envs[0]['salt'] is not None)
    variants = collections.Counter(len(env_variants(envs)) for envs in programs.values())
    print(f'programs in more than one entry {sum(len(envs) > 1 for envs in programs.values())}; with more than one '
          f'.env (other constant buffer words read in another pipeline) {sum(n for k, n in variants.items() if k > 1)}, '
          f'up to {max(variants, default=0)} variants')
    if salts:
        print('native translator salts: ' + ', '.join(f'{salt} ({count})' for salt, count in salts.most_common()))
    if manifest:
        # Matched under the cache's title (from its file name); a hash the zip has only under another title is not.
        known = collections.Counter(STAGES[s] for h, s in programs if (title, h, STAGES[s]) in manifest)
        unknown = collections.Counter(STAGES[s] for h, s in programs if (title, h, STAGES[s]) not in manifest)
        print(f'in the zip manifest under {title} {sum(known.values())}: ' +
              ', '.join(f'{stage} {count}' for stage, count in sorted(known.items())))
        print(f'not in the zip manifest under {title} {sum(unknown.values())}: ' +
              ', '.join(f'{stage} {count}' for stage, count in sorted(unknown.items())))
    else:
        print('zip manifest: not read')
    combos = collections.Counter(stage_set(entry) for entry in entries)
    print('stage combinations (entries): ' + ', '.join(f'{combo} {count}' for combo, count in combos.most_common(10)))
    return report_problems(problems)


def dump_env_text(env):
    """ShaderDumpEnv::Format (shader_dump_env.h) of the environment FileEnvironment::Dump builds."""
    def hexs(value):  # std::hex << std::showbase: zero is printed without the base
        return f'{value:#x}' if value else '0'
    lines = ['vibeden-shader-env 1',
             f'start_address {hexs(env["start_address"])}',
             f'initial_offset {hexs(env["initial_offset"])}',
             f'local_memory_size {hexs(env["local_memory_size"])}',
             f'shared_memory_size {hexs(env["shared_memory_size"])}',
             'workgroup_size ' + ' '.join(str(v) for v in env['workgroup_size']),
             f'texture_bound {env["texture_bound"]}',
             f'stage {env["stage"]}']
    if env['stage'] != COMPUTE:
        lines.append('header ' + ' '.join(hexs(v) for v in env['header']))
        if env['stage'] in (TASK, MESH):
            lines.append('mesh_registers ' + ' '.join(hexs(v) for v in env['mesh_registers']))
            lines.append('mesh_primitive_header ' + ' '.join(hexs(v) for v in env['mesh_primitive_header']))
    reads = sorted(((key >> 32, key & 0xffffffff, value) for key, value in env['cbuf_values']))
    lines += [f'cbuf {bank} {hexs(offset)} {hexs(value)}' for bank, offset, value in reads]
    return '\n'.join(lines + ['end']) + '\n'


def dump_code(env):
    """The .ash of DumpImpl: the code past the initial offset and the zero padding; None when nothing is past it."""
    code, offset = env['code'], env['initial_offset']
    if len(code) <= offset:
        return None
    body = code[offset:]
    padding = (32 - ((len(body) + INST_SIZE) % 32)) % 32
    return body + bytes(INST_SIZE + padding)


def title_of(path):
    match = re.match(r'([0-9a-f]{16})', os.path.basename(path))
    return match.group(1) if match else 'unknown'


def command_extract(args):
    version, entries, problems = load(args.file)
    programs, conflicts = unique_programs(entries)
    wanted = {int(h, 16) for h in args.hash} if args.hash else None
    os.makedirs(args.outdir, exist_ok=True)
    prefix = f'{title_of(args.file)}-cachev{version}'
    written = 0
    extra_note = []
    extra = 0
    for (program_hash, stage), envs in sorted(programs.items()):
        if wanted is not None and program_hash not in wanted:
            continue
        name = f'{prefix}_{program_hash:016x}_{STAGES[stage]}'
        if (program_hash, stage) in conflicts:
            problems.append(f'{name}: cached with two different codes or fixed environment fields, not written')
            continue
        code = dump_code(envs[0])
        if code is None:
            problems.append(f'{name}: {len(envs[0]["code"])} bytes of code, nothing past the initial offset, not written')
            continue
        texts = env_variants(envs)
        # The last variant under the plain name; with --variants, the others as <prefix>-v<n>_<hash>_<stage>.
        outputs = [(name, texts[-1])]
        if args.variants:
            outputs += [(f'{prefix}-v{n}_{program_hash:016x}_{STAGES[stage]}', text)
                        for n, text in enumerate(texts[:-1], start=1)]
        for out_name, text in outputs:
            with open(os.path.join(args.outdir, out_name + '.ash'), 'wb') as file:
                file.write(code)
            with open(os.path.join(args.outdir, out_name + '.env'), 'w', encoding='utf-8', newline='\n') as file:
                file.write(text)
        written += 1
        extra += len(outputs) - 1
        skipped_variants = len(texts) - len(outputs)
        if skipped_variants:
            extra_note.append(skipped_variants)
    if wanted is not None:
        missing = wanted - {h for h, _ in programs}
        problems += [f'hash {h:016x} is not in the cache' for h in sorted(missing)]
    print(f'{written} programs written to {args.outdir} as {prefix}_<hash>_<stage>.ash/.env '
          f'(lowered by the build that wrote version {version}, not by this tree); other .env variants '
          + (f'written: {extra}' if args.variants else
             f'not written (--variants writes them): {sum(extra_note)} of {len(extra_note)} programs'))
    return report_problems(problems)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    listing = commands.add_parser('list')
    listing.add_argument('file')
    listing.add_argument('--tsv', action='store_true')
    listing.set_defaults(run=command_list)
    summary = commands.add_parser('summary')
    summary.add_argument('file')
    summary.add_argument('--manifest', default=MANIFEST)
    summary.set_defaults(run=command_summary)
    extract = commands.add_parser('extract')
    extract.add_argument('file')
    extract.add_argument('outdir')
    extract.add_argument('--hash', action='append')
    extract.add_argument('--variants', action='store_true')
    extract.set_defaults(run=command_extract)
    args = parser.parse_args()
    try:
        return args.run(args)
    except CacheError as error:
        print(f'PROBLEM {error}')
        return 1


if __name__ == '__main__':
    sys.exit(main())

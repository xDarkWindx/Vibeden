#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests of shader_zip.py on a scratch archive (python3 -I tools/dumps/test_shader_zip.py; exit 0 and "ok").

What they hold: an arrival with one name under two contents is refused whole, whether the two are members of one zip,
files in subfolders of one tree, or come from two paths, or one is already kept; after a refusal the archive, the
manifest and the summary are byte for byte what they were; identical copies are stored once; drop refuses a pattern
that matches nothing. Docs: docs/dumps/README.md, Dump.1 (Dump-B1).
"""
import argparse
import importlib.util
import os
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('shader_zip', os.path.join(HERE, 'shader_zip.py'))
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)


def redirect(base):
    tool.DUMPS = base
    tool.ARCHIVE = os.path.join(base, 'shaders.zip')
    tool.MANIFEST = os.path.join(base, 'shaders.manifest.tsv')
    tool.CONTENTS = os.path.join(base, 'CONTENTS.md')


def state():
    result = []
    for path in (tool.ARCHIVE, tool.MANIFEST, tool.CONTENTS):
        with open(path, 'rb') as file:
            result.append(file.read())
    return result


def make_zip(path, members):
    with zipfile.ZipFile(path, 'w') as archive:
        for name, data in members:
            archive.writestr(name, data)


def make_tree(base, members):
    for name, data in members:
        os.makedirs(os.path.dirname(os.path.join(base, name)), exist_ok=True)
        with open(os.path.join(base, name), 'wb') as file:
            file.write(data)


def add(origin, *paths):
    return tool.command_add(argparse.Namespace(origin=origin, paths=list(paths)))


def main():
    with tempfile.TemporaryDirectory() as scratch:
        redirect(os.path.join(scratch, 'dumps'))
        first = os.path.join(scratch, 'first.zip')
        make_zip(first, [('dump/a.bin', b'program a'), ('dump/b.bin', b'program b')])
        assert add('first', first) == 0
        assert sorted(tool.read_archive()) == ['a.bin', 'b.bin']
        before = state()

        # One zip, two members with the same base name and other bytes: refused whole, nothing written.
        clash_zip = os.path.join(scratch, 'clash.zip')
        make_zip(clash_zip, [('run-a/shared.bin', b'first program'), ('run-b/shared.bin', b'second program'),
                             ('run-a/new.bin', b'new program')])
        assert add('clash-zip', clash_zip) == 1
        assert state() == before
        assert 'shared.bin' not in tool.read_archive() and 'new.bin' not in tool.read_archive()

        # One tree, the same in two subfolders.
        clash_tree = os.path.join(scratch, 'tree')
        make_tree(clash_tree, [('run-a/shared.bin', b'first program'), ('run-b/shared.bin', b'second program')])
        assert add('clash-tree', clash_tree) == 1
        assert state() == before

        # Two paths of one arrival.
        other = os.path.join(scratch, 'other.zip')
        make_zip(other, [('dump/c.bin', b'one content')])
        another = os.path.join(scratch, 'another.zip')
        make_zip(another, [('dump/c.bin', b'another content')])
        assert add('clash-paths', other, another) == 1
        assert state() == before

        # A name already kept, with other bytes.
        kept = os.path.join(scratch, 'kept.zip')
        make_zip(kept, [('dump/a.bin', b'not program a'), ('dump/d.bin', b'program d')])
        assert add('clash-kept', kept) == 1
        assert state() == before

        # Identical copies, inside the arrival and against the archive, are stored once and are no conflict.
        same = os.path.join(scratch, 'same.zip')
        make_zip(same, [('run-a/e.bin', b'program e'), ('run-b/e.bin', b'program e'), ('dump/a.bin', b'program a')])
        assert add('same', same) == 0
        kept_files = tool.read_archive()
        assert sorted(kept_files) == ['a.bin', 'b.bin', 'e.bin'] and kept_files['e.bin'] == b'program e'
        assert tool.read_manifest()['e.bin']['origin'] == 'same' and tool.read_manifest()['a.bin']['origin'] == 'first'
        assert tool.command_check(None) == 0

        before = state()
        assert tool.command_drop(argparse.Namespace(reason='none', patterns=['a.bin', 'missing*'])) == 1
        assert state() == before
        assert tool.command_drop(argparse.Namespace(reason='done', patterns=['a.*'])) == 0
        assert sorted(tool.read_archive()) == ['b.bin', 'e.bin'] and tool.command_check(None) == 0
    print('ok')
    return 0


if __name__ == '__main__':
    sys.exit(main())

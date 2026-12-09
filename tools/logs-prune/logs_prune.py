#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Keeps the saved logs that still serve and removes the rest (the user's rule, 2026-12-09).

The saved logs only grow otherwise: tools/windows/vibeden.ps1 calls this after 'logs -Push' and 'logs -Pack', on the
local logs\\archived folder and on the tree it pushes to the logs branch.

A run is a log named <YYYYMMDD-HHMMSS>_<tree>_<profile>_<commit>.txt with its sidecars (<run>.info,
<run>.frametimes<N>.csv: every file named <run>.<something>). From the log come its games (the title IDs of the
"Booting game:" lines) and its machine ("Host CPU:"); from the .info, its commit and the variables of its arm.

What stays:
  - the work in progress, whole: every run of the --keep-days x 24 hours before the newest saved run (default 1: a
    session that crosses midnight is one session), repeats included (a round is read whole, and its repeats are its
    noise) and the runs that booted no game too (a start that failed and the output of the tests are what a debugging
    session is about). Nothing so recent is ever removed; these runs count for the working set of their game;
and, of the older runs, per game:
  - never a run that booted no game, nor a sidecar whose run is not there;
  - of the runs of the same build and arm (commit, profile and variables) on the same machine, only the newest: a
    repeat adds nothing;
  - the performance history, outside the count and per machine: the newest baseline run (no variable beyond the
    statistics level and the debug server) with a frame CSV of each day, for the newest 14 days that have one, and of
    each week before;
  - the working set: with the recent ones, the newest of the other runs up to --keep (8), whatever the machine.
A run of two games stays while either game keeps it. Whether an error a log shows is already fixed is not something
a file says: such runs leave by age like the others. Any other file (a packed zip, a CPU profile .json, a log whose
name has no real date and time) is not a run: the newest --loose-keep of them stay. To keep a session for good, move
its files to a subfolder: only the files directly in DIR are looked at.

  logs_prune.py folder DIR [--keep 8] [--keep-days 1] [--loose-keep 8] [--dry-run]
      deletes the files in DIR (not in its subfolders)
  logs_prune.py branch --repo DIR --rev COMMIT [--keep 8] [--keep-days 1] [--loose-keep 8] [--dry-run]
      writes a commit on top of COMMIT without the removed files and prints it; no ref is moved and nothing is
      pushed (the caller pushes), and neither the working tree nor the index of DIR is touched

The last line of the output is for the caller: 'RESULT unchanged', 'RESULT removed=<files>' (folder) or
'RESULT commit=<id>' (branch). Exit 0 when the rule was applied, 2 on an error (the selection is complete before the
first delete, so an error found while reading removes nothing).
"""
import argparse
import datetime
import os
import re
import subprocess
import sys
import tempfile

RUN_NAME = re.compile(r'^(\d{8})-(\d{6})_(?:[^_]+)_(.+)_([0-9A-Za-z]+)\.txt$')
SIDECAR_NAME = re.compile(r'^\d{8}-\d{6}_.+\.txt\..+$')
FRAME_CSV = re.compile(r'\.frametimes\d*\.csv$')
BOOT = re.compile(rb'Booting game: ([0-9A-Fa-f]{16})(?: \| ([^|\r\n]*))?')
HOST = re.compile(rb'Host CPU: ([^|\r\n]*)')
# The two lines above as one extended regular expression, for git grep.
LOG_GREP = '(Booting game: [0-9A-Fa-f]{16}( \\| [^|]*)?|Host CPU: [^|]*)'
INFO_COMMIT = re.compile(r'^# Commit:\s*([0-9a-fA-F]{7,40})', re.M)
INFO_VARIABLE = re.compile(r'^# ([A-Z][A-Z0-9_]*)=(.*?)\s*$', re.M)
# What a baseline run may set: how much it measures and the debug server; anything else is an arm of an experiment.
BASELINE_VARIABLES = {'EDEN_BACK_THREAD_STATS', 'EDEN_NX2_DEBUG_SERVER'}
HISTORY_DAYS = 14
IDENTITY = ['-c', 'user.name=vibeden-logs', '-c', 'user.email=logs@vibeden.invalid']


class PruneError(Exception):
    pass


def read_log(data):
    """(games, host) of the text of a log, or of the lines git grep took from it: {title id: name}, CPU name."""
    games = {match.group(1).decode().upper(): (match.group(2) or b'').decode('utf-8', 'replace').strip()
             for match in BOOT.finditer(data)}
    host = HOST.search(data)
    return games, (host.group(1).decode('utf-8', 'replace').strip() if host else '')


def read_info(text):
    """(commit, variables) of a .info; (None, None) without one: the arm is then the profile of the file name."""
    if text is None:
        return None, None
    commit = INFO_COMMIT.search(text)
    return (commit.group(1)[:7].lower() if commit else None), dict(INFO_VARIABLE.findall(text))


def bucket(day, recent):
    """The history slot of a day: the day itself among the recent ones, its ISO week before."""
    if day in recent:
        return day
    year, week, _ = datetime.date(int(day[:4]), int(day[4:6]), int(day[6:8])).isocalendar()
    return f'{year}-W{week:02d}'


def stamp(match):
    """When a run started, from its name; None when the digits are not a date and a time."""
    try:
        return datetime.datetime.strptime(match.group(1) + match.group(2), '%Y%m%d%H%M%S')
    except ValueError:
        return None


def select(paths, logs, infos, sizes, keep, loose_keep, loose_order, keep_days=1):
    """What goes.

    paths: every file, as the target names it ('/' between folders). logs: run path -> (games, host).
    infos: run path -> (commit, variables). sizes: path -> bytes (for the report). loose_order: path -> sort key of
    a file that is not of a run (newest last). keep_days: the days before the newest run in which nothing is removed.
    Returns (remove, lines, dropped_runs).
    """
    runs, started = {}, {}
    for path in paths:
        match = RUN_NAME.match(path.rsplit('/', 1)[-1])
        # A name whose digits are no date is not a run: it is kept or not as the other files are, and it cannot stop
        # the pruning of the rest.
        if match and (when := stamp(match)) is not None:
            runs[path] = match
            started[path] = when
    members = {run: [run] for run in runs}
    loose, orphans = [], []
    for path in paths:
        if path in runs:
            continue
        # A sidecar is named after its run: <run>.info, <run>.frametimes1.csv. The longest run name wins.
        owner = None
        for run in runs:
            if path.startswith(run + '.') and (owner is None or len(run) > len(owner)):
                owner = run
        if owner:
            members[owner].append(path)
        elif SIDECAR_NAME.match(path.rsplit('/', 1)[-1]):
            orphans.append(path)
        else:
            loose.append(path)

    def order(run):
        return (runs[run].group(1), runs[run].group(2), run)

    by_group, names = {}, {}
    arm_of = {}
    for run, match in runs.items():
        games, host = logs.get(run, ({}, ''))
        commit, variables = infos.get(run, (None, None))
        arm = (commit or match.group(4)[:7].lower(), match.group(3),
               tuple(sorted(variables.items())) if variables is not None else None)
        baseline = variables is not None and set(variables) <= BASELINE_VARIABLES
        measured = any(FRAME_CSV.search(member) for member in members[run])
        arm_of[run] = (arm, baseline and measured)
        for title, name in games.items():
            by_group.setdefault((title, host), []).append(run)
            if name:
                names.setdefault(title, {}).setdefault(name, 0)
                names[title][name] += 1

    lines = []
    # The work in progress: nothing of the last keep_days x 24 h before the newest run is removed, whatever it is.
    recent = set()
    if started:
        since = max(started.values()) - datetime.timedelta(days=keep_days)
        recent = {run for run, when in started.items() if when > since}
    kept = set(recent)
    hours = 24 * keep_days
    for title in sorted({title for title, _ in by_group}):
        distinct, history, total, repeats = [], [], 0, 0
        current = {run for (other, _), group in by_group.items() if other == title for run in group if run in recent}
        for host in sorted(host for other, host in by_group if other == title):
            group = sorted(by_group[(title, host)], key=order, reverse=True)
            total += len(group)
            # The newest run of each build and arm on this machine; the older ones repeat it.
            newest_of_arm, seen = [], set()
            for run in group:
                if arm_of[run][0] in seen:
                    repeats += run not in current
                    continue
                seen.add(arm_of[run][0])
                newest_of_arm.append(run)
            distinct.extend(newest_of_arm)
            # The history is per machine: the same build measures differently on each.
            candidates = [run for run in newest_of_arm if arm_of[run][1]]
            daily = set(sorted({runs[run].group(1) for run in candidates}, reverse=True)[:HISTORY_DAYS])
            slots = set()
            for run in candidates:
                slot = bucket(runs[run].group(1), daily)
                if slot not in slots:
                    slots.add(slot)
                    history.append(run)
        older = sorted((run for run in distinct if run not in history and run not in current), key=order,
                       reverse=True)[:max(0, keep - len(current))]
        kept.update(history)
        kept.update(current)
        kept.update(older)
        label = max(names[title], key=names[title].get) if title in names else '?'
        lines.append(f'  {title} {label}: {len(current) + len(older)} working ({len(current)} of the last {hours} h) + '
                     f'{len(set(history) - current)} history of {total} run(s); {repeats} older repeat(s) of a build '
                     f'and arm')
    no_game = [run for run in runs if not logs.get(run, ({}, ''))[0]]
    if no_game:
        lines.append(f'  no game booted: {sum(1 for run in no_game if run in recent)} of {len(no_game)} run(s) kept '
                     f'(those of the last {hours} h)')

    remove = []
    for run in sorted(runs):
        if run not in kept:
            remove.extend(members[run])
    remove.extend(sorted(orphans))
    if orphans:
        lines.append(f'  sidecars without their run: 0 of {len(orphans)} kept')
    loose.sort(key=lambda path: (loose_order.get(path, 0), path), reverse=True)
    remove.extend(loose[loose_keep:])
    if loose:
        lines.append(f'  other files (not of a run): {min(len(loose), loose_keep)} of {len(loose)} kept')
    dropped_runs = sum(1 for run in runs if run not in kept)
    size = sum(sizes.get(path, 0) for path in remove)
    lines.insert(0, f'logs-prune: {len(runs) - dropped_runs} of {len(runs)} run(s) stay, {len(remove)} file(s) go '
                    f'({size / 1048576:.1f} MiB); the last {hours} h whole, working set of {keep} per game, performance '
                    f'history outside it')
    return remove, lines, dropped_runs


def prune_folder(args):
    root = args.dir
    if not os.path.isdir(root):
        raise PruneError(f'not a folder: {root}')
    paths = sorted(name for name in os.listdir(root) if os.path.isfile(os.path.join(root, name)))
    logs, infos, sizes, order = {}, {}, {}, {}
    for name in paths:
        full = os.path.join(root, name)
        stat = os.stat(full)
        sizes[name] = stat.st_size
        order[name] = stat.st_mtime
        if (match := RUN_NAME.match(name)) and stamp(match) is not None:
            with open(full, 'rb') as file:
                logs[name] = read_log(file.read())
            info = None
            if os.path.isfile(full + '.info'):
                with open(full + '.info', encoding='utf-8-sig', errors='replace') as file:
                    info = file.read()
            infos[name] = read_info(info)
    remove, lines, _ = select(paths, logs, infos, sizes, args.keep, args.loose_keep, order, args.keep_days)
    for line in lines:
        print(line)
    if not remove:
        print('RESULT unchanged')
        return
    if args.dry_run:
        for name in remove:
            print(f'  would remove {name}')
        print('RESULT unchanged')
        return
    for name in remove:
        os.remove(os.path.join(root, name))
    print(f'RESULT removed={len(remove)}')


def git(repo, *command, data=None, env=None, ok=(0,)):
    result = subprocess.run(['git', '-C', repo, *command], input=data, capture_output=True, env=env)
    if result.returncode not in ok:
        raise PruneError(f"git {' '.join(command[:2])} failed: {result.stderr.decode('utf-8', 'replace').strip()}")
    return result.stdout


def read_tree(repo, rev):
    """(paths, sizes, logs, infos) of a commit, without checking it out."""
    paths, sizes, blobs = [], {}, {}
    for entry in git(repo, 'ls-tree', '-r', '-l', '-z', rev).split(b'\0'):
        if not entry:
            continue
        meta, path = entry.split(b'\t', 1)
        path = path.decode('utf-8', 'surrogateescape')
        paths.append(path)
        fields = meta.split()
        blobs[path] = fields[2].decode()
        sizes[path] = int(fields[3]) if fields[3].isdigit() else 0
    found = {}
    # Exit 1 is "no line matched": a tree without a single game is not an error here.
    prefix = rev.encode() + b':'
    for line in git(repo, 'grep', '-z', '-a', '-o', '-E', LOG_GREP, rev, '--', '*.txt', ok=(0, 1)).split(b'\n'):
        if not line:
            continue
        name, _, text = line.partition(b'\0')
        if not name.startswith(prefix):
            raise PruneError(f'git grep printed a line this tool does not read: {line[:120]!r}')
        found.setdefault(name[len(prefix):].decode('utf-8', 'surrogateescape'), []).append(text)
    logs = {path: read_log(b'\n'.join(texts)) for path, texts in found.items()}
    infos = {}
    for path in paths:
        if RUN_NAME.match(path.rsplit('/', 1)[-1]) and path + '.info' in blobs:
            text = git(repo, 'cat-file', 'blob', blobs[path + '.info']).decode('utf-8-sig', 'replace')
            infos[path] = read_info(text)
    return paths, sizes, logs, infos


def commit_without(repo, rev, remove, message):
    """A commit on top of rev without the paths in remove; touches no ref, index or working tree of repo."""
    handle, index = tempfile.mkstemp(prefix='vibeden-logs-prune-index-')
    os.close(handle)
    os.remove(index)
    env = dict(os.environ, GIT_INDEX_FILE=index)
    try:
        git(repo, 'read-tree', rev, env=env)
        git(repo, 'update-index', '--force-remove', '-z', '--stdin', env=env,
            data=b''.join(path.encode('utf-8', 'surrogateescape') + b'\0' for path in remove))
        tree = git(repo, 'write-tree', env=env).decode().strip()
        return git(repo, *IDENTITY, 'commit-tree', tree, '-p', rev, '-m', message, env=env).decode().strip()
    finally:
        if os.path.exists(index):
            os.remove(index)


def prune_branch(args):
    repo = args.repo
    rev = git(repo, 'rev-parse', '--verify', '--quiet', args.rev + '^{commit}').decode().strip()
    paths, sizes, logs, infos = read_tree(repo, rev)
    # A file that is not of a run has no time in its name: its path orders it (the day folder comes first).
    remove, lines, dropped_runs = select(paths, logs, infos, sizes, args.keep, args.loose_keep, {}, args.keep_days)
    for line in lines:
        print(line)
    if not remove or args.dry_run:
        for path in remove:
            print(f'  would remove {path}')
        print('RESULT unchanged')
        return
    message = (f'logs: prune to {args.keep} run(s) per game plus the performance history, drop {dropped_runs} '
               f'run(s), {len(remove)} file(s)')
    commit = commit_without(repo, rev, remove, message)
    left = len(git(repo, 'ls-tree', '-r', '--name-only', '-z', commit).split(b'\0')) - 1
    if left != len(paths) - len(remove):
        raise PruneError(f'the pruned tree has {left} files, expected {len(paths) - len(remove)}: commit not used')
    print(f'RESULT commit={commit}')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='target', required=True)
    folder = sub.add_parser('folder', help='a local folder of saved runs')
    folder.add_argument('dir')
    branch = sub.add_parser('branch', help='a commit of the logs branch')
    branch.add_argument('--repo', required=True)
    branch.add_argument('--rev', required=True)
    for target in (folder, branch):
        target.add_argument('--keep', type=int, default=8, help='working runs kept per game (default 8)')
        target.add_argument('--keep-days', type=int, default=1,
                            help='days before the newest run in which nothing is removed (default 1)')
        target.add_argument('--loose-keep', type=int, default=8, help='files that are not of a run kept (default 8)')
        target.add_argument('--dry-run', action='store_true', help='say what would go, remove nothing')
    args = parser.parse_args()
    if args.keep < 1 or args.keep_days < 1 or args.loose_keep < 0:
        parser.error('--keep and --keep-days must be at least 1 and --loose-keep at least 0')
    # A pipe on Windows takes the ANSI code page: a game title or a file name outside it must not end the pruning with
    # a traceback before the first delete (and so every time, for as long as that run stays).
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(errors='backslashreplace')
    try:
        if args.target == 'folder':
            prune_folder(args)
        else:
            prune_branch(args)
    except PruneError as error:
        print(f'logs-prune: ERROR: {error}', file=sys.stderr)
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main())

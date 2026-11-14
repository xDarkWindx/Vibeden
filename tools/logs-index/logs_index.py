#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Index and checker of the reference logs kept in docs/logs (docs/logs/README.md has the rules).

  python3 -I tools/logs-index/logs_index.py            writes docs/logs/INDEX.md
  python3 -I tools/logs-index/logs_index.py --check    also fails (exit 1) on a broken rule

One row per run (a <stamp>_<tree>_<profile>_<commit>.txt.gz with its .info and frame CSV): game, commit, profile and
variables from the .info, the watched settings that are not at their default, and numbers read from the files. The frame
numbers are over the WHOLE CSV, load screens included: they locate a run, they do not replace tools/perf-report, which
works on the window of the scene.

CPU profiles (perfil-cpu-<run stem>[_<note>].json.gz, the output of tools/diagsession-json) get a table of their own:
the run they belong to, duration, samples, cores busy, whether the names came from a matching PDB, and the busiest
threads. --check fails on a profile that is not readable JSON of that tool; it warns about a profile whose name does
not carry the stem of a run kept in the same folder, and about one captured without a matching PDB.

Attachments (anexo-<what>.<jpg|png|webp|csv|txt|json|gz>: screenshots and other evidence that goes with a round)
get a third table: folder, file, kind, size. --check fails on an attachment above 1 MiB and warns about one the
folder's README row does not name, because a picture without a caption is not evidence.

--check fails on: an unreadable .gz (whatever its name), any frame CSV of a run with a line that is not the header, a comment or a
pair of `%llu.%03llu` numbers (the first frametime empty) (the run then publishes no frame numbers); two files with the same content; a log without its .info; a folder that is not in
the table of docs/logs/README.md, or a row there without its folder; the whole directory above 50 MiB. It warns (without
failing) about a file whose name is none of run, profile, attachment, .info or frame CSV, a .info without a commit
(the commit then comes from the file name), a run no doc cites outside docs/logs and the validation log, a run without a frame CSV, a folder
above 1 MiB, and a reference game with fewer than two runs kept. It reads files as data and runs nothing from them.
"""
import argparse
import gzip
import hashlib
import json
import os
import re
import sys

GAMES = {
    '04007EF01F8AE000': 'FE',
    '040074A01BF12000': 'Bananza',
    '0400A3A01EE4C000': 'Pokopia',
    '0400486024DEC000': 'Ocarina',
    '0400D4201C6EA000': 'Mario Tennis Fever',
    '040077201BE50000': 'Kirby Air Riders',
    '0400E88025B1A000': 'StarFox',
}
PROFILE = re.compile(r'^perfil-cpu-(.+)\.json\.gz$')
ATTACHMENT = re.compile(r'^anexo-(.+)\.(jpg|png|webp|csv|txt|json|gz)$')
ATTACHMENT_LIMIT = 1024 * 1024
RUN = re.compile(r'^(\d{8})-(\d{6})_([^_]+)_(.+)_([0-9a-f]{7,40})\.txt\.gz$')
TOTAL_LIMIT = 50 * 1024 * 1024
FOLDER_WARN = 1024 * 1024
MIN_PER_GAME = 2  # runs kept per reference game, whatever their item's state (docs/logs/README.md)


def sha(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as file:
        for chunk in iter(lambda: file.read(1 << 20), b''):
            digest.update(chunk)
    return digest.hexdigest()


def read_log(path):
    with gzip.open(path, 'rt', encoding='utf-8', errors='replace') as file:
        return file.read().splitlines()


def info_fields(path):
    fields = {'env': [], 'watched': ''}
    if not os.path.exists(path):
        return None
    with open(path, encoding='utf-8-sig', errors='replace') as file:
        for line in file:
            line = line.rstrip('\n')
            match = re.match(r'^# (Commit|BuildType|Branch):\s+(\S+)', line)
            if match:
                fields[match.group(1)] = match.group(2)
            match = re.match(r'^# (EDEN_[A-Z0-9_]+=.*)$', line)
            if match:
                fields['env'].append(match.group(1))
            match = re.match(r'^#\s+settings watched[^:]*:\s*(.*)$', line)
            if match:
                starred = [item.strip().rstrip('*') for item in match.group(1).split(',') if item.strip().endswith('*')]
                fields['watched'] = ', '.join(starred)
    return fields


CSV_HEADER = 't_ms,frametime_ms'
MS_TEXT = re.compile(r'^[0-9]+\.[0-9]{3}$')  # MsText in video_core/frame_stats.h


def frame_numbers(path):
    """(numbers, error). The writer (CsvText in video_core/frame_stats.h) emits a `# frametimes:` comment line, the
    header `t_ms,frametime_ms`, rows `<t>,<frametime>` (the first row has an EMPTY frametime: no previous frame) and
    `#` comment lines (the footer). Only those are skipped; any other line is an error and the run gets no frame
    numbers at all, never the numbers of a subset (Logs-B1, docs/logs/README.md Logs.2 and Logs.5)."""
    times = []
    rows = 0
    with open(path, encoding='utf-8', errors='replace') as file:
        for number, line in enumerate(file, 1):
            text = line.strip()
            if not text or text.startswith('#') or (text == CSV_HEADER and rows == 0):
                continue
            parts = text.split(',')
            # By format, not by conversion (Logs.5): float() accepts NaN, inf, 1e3 and signs, which the writer never
            # emits. A field is what MsText prints (`%llu.%03llu`); the frametime is empty on the first data row only.
            valid = len(parts) == 2 and MS_TEXT.match(parts[0]) and (
                parts[1] == '' if rows == 0 else MS_TEXT.match(parts[1]))
            if not valid:
                return None, f'unreadable frame row at line {number}: {text[:40]!r}'
            if rows:
                times.append(float(parts[1]))
            rows += 1
    if not times:
        return None, None
    ordered = sorted(times)
    total_ms = sum(times)
    worst = ordered[-max(1, len(ordered) // 100):]
    return {
        'frames': len(times),
        'seconds': total_ms / 1000.0,
        'median_fps': 1000.0 / ordered[len(ordered) // 2] if ordered[len(ordered) // 2] > 0 else 0.0,
        'over40_per_min': sum(1 for value in times if value > 40.0) * 60000.0 / total_ms if total_ms > 0 else 0.0,
        'low1_fps': 1000.0 * len(worst) / sum(worst) if sum(worst) > 0 else 0.0,
        'low1_frames': len(worst),
    }, None


def log_numbers(lines):
    game = ''
    last = 0.0
    failed = rejected = 0
    for line in lines:
        if not game:
            match = re.search(r'Booting game: ([0-9A-Fa-f]{16})', line)
            if match:
                game = match.group(1).upper()
        match = re.match(r'^\[\s*([0-9.]+)\]', line)
        if match:
            last = float(match.group(1))
        if 'Native graphics draw failed' in line:
            failed += 1
        elif 'shader rejected' in line:
            rejected += 1
    return GAMES.get(game, game or '?'), last, failed, rejected


def read_profile(path, folder, name, tail, digest, problems):
    try:
        with gzip.open(path, 'rt', encoding='utf-8') as file:
            data = json.load(file)
        meta = data['meta']
        if meta.get('tool') != 'diagsession-json':
            raise ValueError('not a diagsession-json file')
        threads = sorted(data.get('threads', []), key=lambda item: item.get('pct_of_process', 0), reverse=True)
        return {
            'folder': folder, 'name': name, 'tail': tail, 'sha': digest[:8], 'kib': os.path.getsize(path) // 1024,
            'process': meta.get('process', '?'), 'seconds': float(meta.get('duration_s', 0)),
            'samples': int(meta.get('samples_process', 0)), 'cores': float(meta.get('avg_cores_busy', 0)),
            'pdb': 'matching PDB' in str(meta.get('symbols', '')),
            'threads': ', '.join(f"{item.get('name', '?')} {item.get('pct_of_process', 0):.0f}%" for item in threads[:4]),
        }
    except (OSError, EOFError, ValueError, KeyError, TypeError) as error:
        problems.append(f'unreadable profile: {folder}/{name} ({error})')
        return None


def collect(root):
    runs, profiles, attachments, problems, warnings = [], [], [], [], []
    hashes = {}
    total = 0
    folders = sorted(name for name in os.listdir(root) if os.path.isdir(os.path.join(root, name)))
    for folder in folders:
        base = os.path.join(root, folder)
        size = 0
        for name in sorted(os.listdir(base)):
            path = os.path.join(base, name)
            if not os.path.isfile(path):
                continue
            size += os.path.getsize(path)
            digest = sha(path)
            if digest in hashes:
                problems.append(f'duplicate content: {folder}/{name} and {hashes[digest]}')
            hashes[digest] = f'{folder}/{name}'
            attachment_match = ATTACHMENT.match(name)
            if attachment_match:
                attachments.append({'folder': folder, 'name': name, 'kind': attachment_match.group(2),
                                    'sha': digest[:8], 'kib': os.path.getsize(path) // 1024})
                if os.path.getsize(path) > ATTACHMENT_LIMIT:
                    problems.append(f'attachment above 1 MiB: {folder}/{name}')
                continue
            profile_match = PROFILE.match(name)
            if profile_match:
                profiles.append(read_profile(path, folder, name, profile_match.group(1), digest, problems))
                continue
            match = RUN.match(name)
            if not match:
                if name.endswith('.gz'):
                    try:
                        read_log(path)
                    except (OSError, EOFError, ValueError) as error:
                        problems.append(f'unreadable: {folder}/{name} ({error})')
                if not name.endswith('.info') and '.frametimes' not in name:
                    warnings.append(f'file name not recognised (not a run, profile or attachment): {folder}/{name}')
                continue
            stem = path[:-len('.gz')]
            try:
                lines = read_log(path)
            except (OSError, EOFError, ValueError) as error:
                problems.append(f'unreadable: {folder}/{name} ({error})')
                continue
            info = info_fields(stem + '.info')
            if info is None:
                problems.append(f'log without .info: {folder}/{name}')
                info = {'env': [], 'watched': ''}
            elif not info.get('Commit'):
                warnings.append(f'.info without a commit, the commit comes from the file name: {folder}/{name}')
            csvs = [os.path.join(base, other) for other in os.listdir(base)
                    if other.startswith(os.path.basename(stem) + '.frametimes') and other.endswith('.csv')]
            # Every CSV of the run is validated (Logs-B3); the numbers come from the largest one when all are valid.
            largest = max(csvs, key=os.path.getsize) if csvs else None
            frames, csv_error = None, None
            for csv_path in sorted(csvs):
                csv_frames, error = frame_numbers(csv_path)
                if error:
                    csv_error = True
                    problems.append(f'broken frame CSV: {folder}/{os.path.basename(csv_path)} ({error})')
                elif csv_path == largest:
                    frames = csv_frames
            if csv_error:
                frames = None
            elif frames is None:
                warnings.append(f'no frame CSV: {folder}/{name}' if not csvs else f'frame CSV without frame rows: {folder}/{name}')
            game, last, failed, rejected = log_numbers(lines)
            runs.append({
                'folder': folder, 'stem': name[:-len('.txt.gz')], 'run': match.group(2), 'tree': match.group(3), 'profile': match.group(4),
                'commit': (info.get('Commit') or match.group(5))[:7], 'build': info.get('BuildType', '?'),
                'env': '; '.join(info['env']), 'watched': info['watched'], 'game': game, 'log_seconds': last,
                'failed': failed, 'rejected': rejected, 'frames': frames, 'sha': digest[:8],
                'kib': os.path.getsize(path) // 1024,
            })
        total += size
        if size > FOLDER_WARN:
            warnings.append(f'folder above 1 MiB: {folder} ({size // 1024} KiB)')
    stems = {(run['folder'], run['stem']) for run in runs}
    for profile in [item for item in profiles if item]:
        if not any(folder == profile['folder'] and profile['tail'].startswith(stem) for folder, stem in stems):
            warnings.append(f"profile not tied to a run kept in its folder: {profile['folder']}/{profile['name']}")
        if not profile['pdb']:
            warnings.append(f"profile without a matching PDB (names are module+RVA): {profile['folder']}/{profile['name']}")
    per_game = {}
    for run in runs:
        per_game[run['game']] = per_game.get(run['game'], 0) + 1
    for game in ('FE', 'Bananza', 'Pokopia', 'Ocarina'):
        if per_game.get(game, 0) < MIN_PER_GAME:
            warnings.append(f'{game}: {per_game.get(game, 0)} run(s) kept, below the floor of {MIN_PER_GAME} '
                            '(keep the next ones that arrive; never prune a game below it)')
    if total > TOTAL_LIMIT:
        problems.append(f'docs/logs holds {total // 1024} KiB, above the 50 MiB limit')
    return folders, runs, [item for item in profiles if item], attachments, problems, warnings, total


def check_readme(root, folders, problems):
    with open(os.path.join(root, 'README.md'), encoding='utf-8') as file:
        text = file.read()
    listed = set(re.findall(r'^\| `([^`/]+)/` \|', text, flags=re.M))
    for folder in folders:
        if folder not in listed:
            problems.append(f'folder without a row in docs/logs/README.md: {folder}')
    for folder in sorted(listed - set(folders)):
        problems.append(f'row in docs/logs/README.md without its folder: {folder}')


def check_attachments(root, attachments, warnings):
    with open(os.path.join(root, 'README.md'), encoding='utf-8') as file:
        text = file.read()
    for item in attachments:
        if item['name'] not in text:
            warnings.append(f"attachment the README does not describe: {item['folder']}/{item['name']}")


def check_citations(docs, runs, warnings):
    texts = []
    for base, _, names in os.walk(docs):
        if os.path.join(docs, 'logs') in base:
            continue
        for name in names:
            if name.endswith('.md') and name != 'validation-log.md':
                with open(os.path.join(base, name), encoding='utf-8', errors='replace') as file:
                    texts.append(file.read())
    whole = '\n'.join(texts)
    for run in runs:
        if run['run'] not in whole and run['folder'] not in whole:
            warnings.append(f"no doc cites run {run['run']} of {run['folder']}")


def readme_cells(root):
    """Folder -> the "analysed in" cell of its row in README.md (the last cell of the row)."""
    cells = {}
    with open(os.path.join(root, 'README.md'), encoding='utf-8') as file:
        for line in file:
            match = re.match(r'^\| `([^`/]+)/` \|', line)
            if match:
                cells[match.group(1)] = line.rstrip('\n').rstrip('|').split('|')[-1].strip()
    return cells


def write_index(root, runs, profiles, attachments, total):
    analysed = readme_cells(root)
    out = [
        '# Índice das partidas guardadas em `docs/logs`',
        '',
        'Gerado por `python3 -I tools/logs-index/logs_index.py`; **não edite à mão**. Uma linha por partida. O que cada',
        'rodada é e onde foi analisada está na tabela de `README.md`; aqui ficam os dados para achar uma partida.',
        '',
        '- **Quadros, FPS mediano, quedas e `1% low` são do CSV inteiro, telas de carga incluídas**: servem para localizar',
        '  a partida, não como medida. A medida é a do `tools/perf-report` na janela da cena, citada no doc da análise.',
        '- "Fora do padrão" são as configurações vigiadas pelo `perf_report` que a partida tinha diferentes do padrão.',
        '- `sha256` é do `.txt.gz` (oito primeiros dígitos).',
        f'- Total guardado: {total // 1024} KiB em {len(set(run["folder"] for run in runs))} pastas, {len(runs)} partidas.',
        '',
        '- Ordem: por jogo, da partida mais nova para a mais velha. "Analisada em" é a seção que diz o que a partida',
        '  mostrou (copiada da linha da pasta no `README.md`).',
        '',
        '| Jogo | Pasta | Partida | Commit | Perfil e variáveis | Fora do padrão | Log (s) | Quadros | FPS mediano | '
        '>40 ms/min | `1% low` | Draws falhados | Recusas de shader | Analisada em | `sha256` | KiB |',
        '| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |',
    ]
    newest_first = sorted(runs, key=lambda item: (item['folder'], item['run']), reverse=True)
    for run in sorted(newest_first, key=lambda item: item['game']):
        frames = run['frames']
        numbers = (f"{frames['frames']} | {frames['median_fps']:.1f} | {frames['over40_per_min']:.0f} | "
                   f"{frames['low1_fps']:.1f} ({frames['low1_frames']})") if frames else '— | — | — | —'
        profile = f"`{run['tree']}` `{run['profile']}`" + (f": `{run['env']}`" if run['env'] else '')
        out.append(f"| {run['game']} | `{run['folder']}` | `{run['run']}` | `{run['commit']}` | {profile} | "
                   f"{run['watched'] or '—'} | {run['log_seconds']:.0f} | {numbers} | {run['failed']} | "
                   f"{run['rejected']} | {analysed.get(run['folder'], '—')} | `{run['sha']}` | {run['kib']} |")
    out += [
        '',
        '## Perfis de CPU',
        '',
        'Saídas de `tools/diagsession-json` guardadas com a partida de que são (o nome do arquivo leva o da partida).',
        'O que o perfil traz e não traz (espera não aparece; pilhas pelo JIT perdem os chamadores) está no `README.md`',
        'daquela ferramenta. "Threads" são as quatro que mais usaram CPU, em % do processo.',
        '',
        '| Pasta | Perfil | Processo | Duração (s) | Amostras | Núcleos ocupados | PDB casado | Threads | Analisada em | '
        '`sha256` | KiB |',
        '| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |',
    ]
    for profile in sorted(profiles, key=lambda item: (item['folder'], item['name']), reverse=True):
        out.append(f"| `{profile['folder']}` | `{profile['name']}` | {profile['process']} | {profile['seconds']:.1f} | "
                   f"{profile['samples']} | {profile['cores']:.1f} | {'sim' if profile['pdb'] else '**não**'} | "
                   f"{profile['threads']} | {analysed.get(profile['folder'], '—')} | `{profile['sha']}` | "
                   f"{profile['kib']} |")
    if not profiles:
        out.append('| — | nenhum guardado | | | | | | | | | |')
    out += [
        '',
        '## Anexos',
        '',
        'Capturas de tela e outras evidências que acompanham uma rodada (`anexo-<o quê>.<ext>`). O que cada um mostra',
        'está na linha da pasta no `README.md`.',
        '',
        '| Pasta | Anexo | Tipo | Analisada em | `sha256` | KiB |',
        '| --- | --- | --- | --- | --- | --- |',
    ]
    for item in sorted(attachments, key=lambda entry: (entry['folder'], entry['name']), reverse=True):
        out.append(f"| `{item['folder']}` | `{item['name']}` | {item['kind']} | {analysed.get(item['folder'], '—')} | "
                   f"`{item['sha']}` | {item['kib']} |")
    if not attachments:
        out.append('| — | nenhum guardado | | | | |')
    with open(os.path.join(root, 'INDEX.md'), 'w', encoding='utf-8') as file:
        file.write('\n'.join(out) + '\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--check', action='store_true', help='fail on a broken rule of docs/logs/README.md')
    parser.add_argument('--root', default=os.path.join(os.path.dirname(__file__), '..', '..', 'docs', 'logs'))
    args = parser.parse_args()
    root = os.path.normpath(args.root)
    folders, runs, profiles, attachments, problems, warnings, total = collect(root)
    check_attachments(root, attachments, warnings)
    check_readme(root, folders, problems)
    check_citations(os.path.dirname(root), runs, warnings)
    write_index(root, runs, profiles, attachments, total)
    for line in warnings:
        print('warning: ' + line)
    for line in problems:
        print('PROBLEM: ' + line)
    print(f'{len(runs)} runs and {len(profiles)} CPU profile(s) and {len(attachments)} attachment(s) in {len(folders)} folders, {total // 1024} KiB; '
          f'{len(problems)} problem(s), {len(warnings)} warning(s)')
    return 1 if args.check and problems else 0


if __name__ == '__main__':
    sys.exit(main())

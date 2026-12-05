#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Keeps the project docs small and findable (AGENTS.md 10).

  python3 -I tools/docs-check/docs_check.py --check
      Exit 1 and one PROBLEM line per: doc above its budget (budgets.tsv), line above the line budget, project
      doc at the top of docs/ that docs/README.md does not list, doc the index lists that does not exist, doc
      path cited by src/ or tools/ that no longer exists, cited section label found neither in the doc nor in
      its record.
  python3 -I tools/docs-check/docs_check.py --tighten
      Lowers each size budget above the default to the doc's present size: a budget only goes down.
  python3 -I tools/docs-check/docs_check.py --commits <base>..<head>
      Exit 1 and one PROBLEM line per commit whose subject or body is above the limits of AGENTS.md 3.
  python3 -I tools/docs-check/docs_check.py archive docs/<doc>.md <label> [<label> ...]
      Moves those sections, text and labels unchanged, to the end of docs/history/<doc>-record.md.
  python3 -I tools/docs-check/docs_check.py plan docs/<doc>.md [--apply] [--keep L,L] [--move L,L]
      The bulk rule: lists (and with --apply moves) the dated sections of a transient kind (report, review,
      request, reading, draft) that are not the last two of their item and that the plan, a handoff or the
      inbox does not point at. Designs, decisions and results stay.
  python3 -I tools/docs-check/docs_check.py sections docs/<doc>.md
      One line per heading: label, kind, bytes.

What it does not see: whether a moved section was still the current truth of its item (the rule keeps what the
last two of an item and what the operational docs point at), and prose that repeats another doc.
"""
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
DOCS = os.path.join(ROOT, 'docs')
BUDGETS = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'budgets.tsv')
INHERITED = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'inherited.txt')
ARCHIVED = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'archived.txt')

HEADING = re.compile(r'^(#{1,6})\s+(.*\S)\s*$')
# CommonMark fence: a run of three or more backticks or tildes. A block closes only on the same character with a run at
# least as long and nothing after it, so a four-backtick example may hold a three-backtick fence and its headings.
FENCE = re.compile(r'^[ \t]*(`{3,}|~{3,})(.*)$')
DATED = re.compile(r'20\d\d-\d\d-\d\d')
# A label is the first token of a heading when it carries a digit ("S15.44", "7.9.57", "V10.3", "25.", "M.2.1",
# "O1.4", "Logs.7") or is a short capital token closed by a dot ("W.", "I.").
LABEL = re.compile(r'^(?:[A-Za-z]{0,6}[.-]?\d[\w.-]*|[A-Z]{1,3}\.)$')
# The kind of a dated section is said by the first words of its title, after the label and before any
# parenthesis: "S13.12 Relato: delta ...", "25. Parecer do diff ...". A word further on ("... (pedido do usuario)")
# says nothing about the kind.
TRANSIENT = re.compile(r'^(Relato|Parecer|Pedido|Leitura|Revis[aã]o|Rascunho|Respostas?|Delta|Entrega|'
                       r'Confer[eê]ncia)$', re.IGNORECASE)
DESIGN = re.compile(r'\b(Desenho( (fechado|curto))?|Fechamento|Problema|Mecanismo)\b', re.IGNORECASE)
TOKEN = re.compile(r'(?<![\w.])([A-Za-z]{0,6}[.-]?\d[\w-]*(?:\.\w+)*)')


def read(path):
    with open(path, encoding='utf-8', newline='') as handle:
        return handle.read()


def write(path, text):
    with open(path, 'w', encoding='utf-8', newline='') as handle:
        handle.write(text)


def label_of(title):
    first = title.split()[0] if title.split() else ''
    if not LABEL.match(first):
        return ''
    return first.rstrip('.:,')


def group_of(label):
    return label.rsplit('.', 1)[0] if '.' in label else ''


def parse(text):
    """Sections in file order: dict(level, title, label, start, end, body_end) over line indexes.

    `end` is where the section's subtree ends (next heading of the same or a higher level); `body_end` is the
    next heading of any level.
    """
    lines = text.splitlines(keepends=True)
    heads = []
    fence = None
    for index, line in enumerate(lines):
        match = FENCE.match(line.rstrip('\r\n'))
        if fence is None:
            # A backtick opener's info string holds no backtick (CommonMark); such a line is inline code, not a fence.
            if match and not (match.group(1)[0] == '`' and '`' in match.group(2)):
                fence = match.group(1)
            if fence is not None:
                continue
        else:
            if (match and match.group(1)[0] == fence[0] and len(match.group(1)) >= len(fence)
                    and not match.group(2).strip()):
                fence = None
            continue
        match = HEADING.match(line.rstrip('\r\n'))
        if match:
            title = match.group(2)
            heads.append({'level': len(match.group(1)), 'title': title, 'label': label_of(title), 'start': index})
    for position, head in enumerate(heads):
        head['body_end'] = heads[position + 1]['start'] if position + 1 < len(heads) else len(lines)
        head['end'] = len(lines)
        for later in heads[position + 1:]:
            if later['level'] <= head['level']:
                head['end'] = later['start']
                break
    return lines, heads


def kind_of(head):
    title = head['title']
    if not DATED.search(title):
        return 'undated'
    words = title.split('(')[0].split()
    if head['label'] and words:
        words = words[1:]
    lead = [word.strip('.,:;') for word in words[:4]]
    if lead and DESIGN.search(lead[0]):
        return 'design'
    if any(TRANSIENT.match(word) for word in lead):
        return 'transient'
    if DESIGN.search(' '.join(words[:8])):
        return 'design'
    return 'dated'


def size(lines, head):
    return sum(len(line.encode('utf-8')) for line in lines[head['start']:head['end']])


def record_path(doc_path):
    name = os.path.basename(doc_path)[:-3]
    return os.path.join(DOCS, 'history', name + '-record.md')


def tokens(text):
    return {token.rstrip('.:,') for token in TOKEN.findall(text)}


def project_docs():
    """Top-level docs that are ours: every docs/*.md but the ones inherited from Eden (inherited.txt)."""
    inherited = set(read(INHERITED).split()) if os.path.exists(INHERITED) else set()
    return sorted(name for name in os.listdir(DOCS) if name.endswith('.md') and name not in inherited)


POINTERS = ('plan.md', 'handoff-planner.md', 'handoff-coder.md', 'handoff-reviewer.md')


def live_text(exclude):
    """The operational pointers: the plan, the three handoffs and the inbox. A report or review one of them
    points at is in use and stays. Boards, the Windows list and the backlog are not in this set on purpose: what
    they point at still resolves, through the record."""
    paths = [os.path.join(DOCS, name) for name in POINTERS]
    inbox = os.path.join(DOCS, 'inbox')
    if os.path.isdir(inbox):
        paths += [os.path.join(inbox, name) for name in sorted(os.listdir(inbox)) if name.endswith('.md')]
    chunks = []
    for path in paths:
        if os.path.exists(path) and os.path.abspath(path) != os.path.abspath(exclude):
            chunks.append(read(path))
    return '\n'.join(chunks)


def plan(doc_path, keep=(), move=()):
    """Returns (lines, heads, decisions): decisions maps a head index to (moves, reason) for dated sections."""
    text = read(doc_path)
    lines, heads = parse(text)
    pointed = tokens(live_text(doc_path))
    by_group = {}
    for index, head in enumerate(heads):
        if head['label'] and kind_of(head) == 'transient':
            by_group.setdefault((group_of(head['label']), head['level']), []).append(index)
    last_two = {index for members in by_group.values() for index in members[-2:]}
    decisions = {}
    covered_until = -1
    for index, head in enumerate(heads):
        if head['start'] < covered_until:
            continue
        kind = kind_of(head)
        if kind == 'undated':
            continue
        inside = [other for other in heads if head['start'] <= other['start'] < head['end']]
        labels = {other['label'] for other in inside if other['label']}
        if head['label'] in move:
            decision = (True, 'asked')
        elif labels & set(keep):
            decision = (False, 'asked')
        elif len(labels - {head['label']}) > 0:
            # A dated section that holds labelled sections is an item, not a round: its children are judged.
            decision = (False, 'container')
        elif kind != 'transient':
            decision = (False, kind)
        elif not head['label']:
            decision = (False, 'no label')
        elif labels & pointed:
            decision = (False, 'pointed at')
        elif index in last_two:
            decision = (False, 'last two of its item')
        else:
            decision = (True, 'transient')
        decisions[index] = decision
        if decision[0]:
            covered_until = head['end']
    return lines, heads, decisions


def move_sections(doc_path, lines, heads, chosen, note):
    """Moves the subtrees of the chosen head indexes to the record, in file order, text unchanged."""
    if not chosen:
        return 0
    moved_lines = set()
    moved_text = []
    for index in sorted(chosen):
        head = heads[index]
        block = lines[head['start']:head['end']]
        moved_text.append(''.join(block))
        moved_lines.update(range(head['start'], head['end']))
    newline = '\r\n' if lines and lines[0].endswith('\r\n') else '\n'
    record = record_path(doc_path)
    name = os.path.basename(doc_path)
    if os.path.exists(record):
        existing = read(record)
        if not existing.endswith('\n'):
            existing += newline
    else:
        existing = ('# Registro de `' + name + '`' + newline + newline +
                    'Seções movidas de `docs/' + name + '`, com o texto e os rótulos como estavam. Só consulta: o que '
                    'vale hoje está no doc.' + newline)
    existing += newline + '<!-- ' + note + ' -->' + newline + newline
    body = ''.join(moved_text)
    if not body.endswith('\n'):
        body += newline
    write(record, existing + body)
    write(doc_path, ''.join(line for index, line in enumerate(lines) if index not in moved_lines))
    return len(chosen)


def cmd_sections(doc_path):
    lines, heads = parse(read(doc_path))
    for head in heads:
        print('%-10s %-9s %7d  %s%s' % (head['label'] or '-', kind_of(head), size(lines, head),
                                         '#' * head['level'] + ' ', head['title'][:90]))
    return 0


def cmd_plan(doc_path, apply, keep, move, note):
    lines, heads, decisions = plan(doc_path, keep, move)
    chosen = [index for index, decision in decisions.items() if decision[0]]
    moved = sum(size(lines, heads[index]) for index in chosen)
    total = sum(len(line.encode('utf-8')) for line in lines)
    for index in sorted(decisions):
        moves, reason = decisions[index]
        head = heads[index]
        print('%-5s %-22s %-10s %7d  %s' % ('MOVE' if moves else 'keep', reason, head['label'] or '-',
                                              size(lines, head), head['title'][:80]))
    print('%s: %d of %d dated sections move, %d of %d KiB' % (os.path.basename(doc_path), len(chosen),
                                                               len(decisions), moved // 1024, total // 1024))
    if apply:
        move_sections(doc_path, lines, heads, chosen, note)
    return 0


def cmd_archive(doc_path, labels, note):
    lines, heads = parse(read(doc_path))
    chosen = []
    missing = []
    for label in labels:
        found = [index for index, head in enumerate(heads) if head['label'] == label]
        if len(found) != 1:
            missing.append('%s (%d headings)' % (label, len(found)))
        else:
            chosen.append(found[0])
    if missing:
        print('PROBLEM: not exactly one heading for: ' + ', '.join(missing))
        return 1
    inner = [index for index in chosen
             if any(heads[other]['start'] < heads[index]['start'] < heads[other]['end'] for other in chosen)]
    count = move_sections(doc_path, lines, heads, [index for index in chosen if index not in inner], note)
    print('%d sections moved to %s' % (count, os.path.relpath(record_path(doc_path), ROOT)))
    return 0


def budgets():
    """budgets.tsv: path under the repository, max KiB (0: none), max bytes of a line (0: none), first line the
    line budget applies to. A project doc at the top of docs/ with no row gets the default row ('docs/*.md')."""
    rows = {}
    for raw in read(BUDGETS).splitlines():
        if not raw.strip() or raw.startswith('#'):
            continue
        fields = raw.split('\t')
        if len(fields) < 4:
            raise SystemExit('PROBLEM: budgets.tsv row with fewer than 4 fields: ' + raw)
        rows[fields[0]] = (int(fields[1]), int(fields[2]), int(fields[3]))
    return rows


BOLD_LABEL = re.compile(r'^\*\*([A-Za-z]{0,6}[.-]?\d[\w-]*(?:\.\w+)*)[ .:]', re.MULTILINE)


def labels_in(path):
    """Labels of the headings, and of the paragraphs that open with a bold label ("**4.1.4 Casos ...**")."""
    if not os.path.exists(path):
        return set()
    text = read(path)
    return {head['label'] for head in parse(text)[1] if head['label']} | set(BOLD_LABEL.findall(text))


CITED = re.compile(r'docs/([A-Za-z0-9_./-]+\.md)(?:[`\'")]*,?\s+(?:se[cç][aã]o\s+|section\s+|§\s*)?'
                   r'([A-Za-z]{0,6}[.-]?\d[\w-]*(?:\.\w+)*))?')


# A doc named by the index: a backticked file name, with no folder and no placeholder.
INDEXED = re.compile(r'`([A-Za-z0-9_-]+\.md)`')
CITING = re.compile(r'\.(h|hpp|cpp|inc|py|sh|ps1|psd1|comp|frag|vert|cmake|txt|md)$')


def citations():
    """(doc path under docs/, label or '', file, line number) for every docs/*.md cited by src/ and tools/."""
    found = []
    for top in ('src', 'tools'):
        for folder, folders, files in os.walk(os.path.join(ROOT, top)):
            folders[:] = [name for name in folders if name not in ('.git', 'docs-check', '__pycache__')]
            for name in files:
                if not CITING.search(name):
                    continue
                path = os.path.join(folder, name)
                try:
                    text = read(path)
                except (UnicodeDecodeError, OSError):
                    continue
                if 'docs/' not in text:
                    continue
                for number, line in enumerate(text.splitlines(), 1):
                    for match in CITED.finditer(line):
                        found.append((match.group(1), (match.group(2) or '').rstrip('.:,'),
                                      os.path.relpath(path, ROOT), number))
    return found


def check():
    problems = []
    rows = budgets()
    default = rows.get('docs/*.md')
    targets = {('docs/' + name): default for name in project_docs()} if default else {}
    targets.update({path: row for path, row in rows.items() if path != 'docs/*.md'})
    for path, (max_kib, max_line, first_line) in sorted(targets.items()):
        full = os.path.join(ROOT, path)
        if not os.path.exists(full):
            problems.append('%s: has a budget row and does not exist' % path)
            continue
        data = read(full)
        used = len(data.encode('utf-8'))
        if max_kib and used > max_kib * 1024:
            problems.append('%s: %d KiB, budget %d KiB (move what was replaced to its record: "archive")'
                            % (path, -(-used // 1024), max_kib))
        if max_line:
            for number, line in enumerate(data.splitlines(), 1):
                if number >= first_line and len(line.encode('utf-8')) > max_line:
                    problems.append('%s:%d: line of %d bytes, budget %d' % (path, number,
                                                                           len(line.encode('utf-8')), max_line))
    index = read(os.path.join(DOCS, 'README.md'))
    for name in project_docs():
        if name != 'README.md' and ('`' + name + '`') not in index:
            problems.append('docs/%s: not listed in docs/README.md (a new doc needs a row and a reason)' % name)
    for name in sorted(set(INDEXED.findall(index.split('## Inherited from Eden')[0]))):
        folders = [ROOT] + [os.path.join(DOCS, folder) for folder in [''] + sorted(os.listdir(DOCS))]
        if not any(os.path.exists(os.path.join(folder, name)) for folder in folders):
            problems.append('docs/README.md: lists `%s`, which does not exist (the row leaves with the doc)' % name)
    archived_list = set(read(ARCHIVED).split()) if os.path.exists(ARCHIVED) else set()
    known = {}
    for doc, label, source, number in citations():
        full = os.path.join(DOCS, doc)
        if not os.path.exists(full):
            archived = os.path.join(DOCS, '_archive', doc)
            if os.path.exists(archived):
                full = archived
            elif doc in archived_list:
                continue
            else:
                problems.append('%s:%d: cites docs/%s, which does not exist' % (source, number, doc))
                continue
        if not label or os.sep in doc:
            continue
        if doc not in known:
            archived_record = os.path.join(DOCS, '_archive', 'history', os.path.basename(doc)[:-3] + '-record.md')
            known[doc] = labels_in(full) | labels_in(record_path(full)) | labels_in(archived_record)
        # Exact, or the cited label is an item whose sections exist ("12.6" when there is a "12.6.1").
        if not any(label == have or have.startswith(label + '.') for have in known[doc]):
            problems.append('%s:%d: cites docs/%s %s, a label found neither in the doc nor in its record'
                            % (source, number, doc, label))
    for problem in problems:
        print('PROBLEM: ' + problem)
    print('docs-check: %d docs with a budget, %d problems' % (len(targets), len(problems)))
    return 1 if problems else 0


def tighten():
    """Lowers every size budget above the default to the doc's size, rounded up to 4 KiB: a budget only goes down."""
    rows = budgets()
    default = rows.get('docs/*.md', (0, 0, 0))[0]
    out = []
    lowered = 0
    for raw in read(BUDGETS).splitlines():
        fields = raw.split('\t')
        full = os.path.join(ROOT, fields[0]) if len(fields) >= 4 and not raw.startswith('#') else ''
        if full and os.path.exists(full) and int(fields[1]) > default:
            fit = max(default, -(-len(read(full).encode('utf-8')) // 4096) * 4)
            if fit < int(fields[1]):
                fields[1] = str(fit)
                lowered += 1
        out.append('\t'.join(fields))
    write(BUDGETS, '\n'.join(out) + '\n')
    print('docs-check: %d budgets lowered' % lowered)
    return 0


SUBJECT_MAX = 150
BODY_MAX_LINES = 6
TRAILER = re.compile(r'^(Co-Authored-By|Claude-Session|Signed-off-by|Origin|Ported-from):', re.IGNORECASE)


def commit_problems(subject, body):
    found = []
    if len(subject) > SUBJECT_MAX:
        found.append('subject of %d characters, limit %d' % (len(subject), SUBJECT_MAX))
    kept = [line for line in body.splitlines() if line.strip() and not TRAILER.match(line)]
    if len(kept) > BODY_MAX_LINES:
        found.append('body of %d lines, limit %d (why and the symptom; the rest is the diff and the docs)'
                     % (len(kept), BODY_MAX_LINES))
    return found


def check_commits(span):
    listed = subprocess.run(['git', '-C', ROOT, 'log', '--format=%H%x00%s%x00%b%x01', span],
                            capture_output=True, text=True, check=False)
    if listed.returncode:
        print('PROBLEM: git log failed for ' + span + ': ' + listed.stderr.strip())
        return 1
    count = 0
    problems = 0
    for entry in listed.stdout.split('\x01'):
        if not entry.strip():
            continue
        sha, subject, body = entry.strip('\n').split('\x00', 2)
        count += 1
        for problem in commit_problems(subject, body):
            problems += 1
            print('PROBLEM: %s: %s' % (sha[:8], problem))
    print('docs-check: %d commits, %d problems' % (count, problems))
    return 1 if problems else 0


def main(argv):
    if len(argv) >= 1 and argv[0] == '--check':
        return check()
    if len(argv) == 1 and argv[0] == '--tighten':
        return tighten()
    if len(argv) == 2 and argv[0] == '--commits':
        return check_commits(argv[1])
    if len(argv) >= 2 and argv[0] in ('sections', 'plan', 'archive'):
        doc_path = os.path.abspath(argv[1])
        if not os.path.exists(doc_path):
            print('PROBLEM: no such doc: ' + argv[1])
            return 1
        rest = argv[2:]
        note = 'moved from docs/' + os.path.basename(doc_path)
        if '--note' in rest:
            position = rest.index('--note')
            note = rest[position + 1]
            del rest[position:position + 2]
        if argv[0] == 'sections':
            return cmd_sections(doc_path)
        if argv[0] == 'archive':
            if not rest:
                print('PROBLEM: archive needs at least one label')
                return 1
            return cmd_archive(doc_path, rest, note)
        keep = move = ()
        if '--keep' in rest:
            keep = tuple(rest[rest.index('--keep') + 1].split(','))
        if '--move' in rest:
            move = tuple(rest[rest.index('--move') + 1].split(','))
        return cmd_plan(doc_path, '--apply' in rest, keep, move, note)
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests of docs_check.py on a small tree built in a temporary folder.

  python3 -I tools/docs-check/test_docs_check.py
"""
import contextlib
import io
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import docs_check  # noqa: E402

DOC = '''# Area

| Item | Estado |
| --- | --- |
| X1 | aberto |

## X1. Item one

### X1.1 Desenho fechado (planejador, 2026-11-01; sobre `aaaaaaa`)

design text

### X1.2 Relato: first delivery (codador, 2026-11-02; `aaaaaaa..bbbbbbb`)

first report

```text
# not a heading
### X9.9 Relato: inside a fence (codador, 2026-11-02)
```

### X1.3 Parecer do diff sobre `bbbbbbb` (revisor, 2026-11-03)

first review

### X1.4 Relato: delta (codador, 2026-11-04; `bbbbbbb..ccccccc`)

second report

### X1.5 Parecer do delta sobre `ccccccc` (revisor, 2026-11-05)

second review

### X1.6 Resultado no Windows (planejador, 2026-11-06; pedido do usuário)

a result, not a report

## X2. Item two

### X2.1 Relato: pointed at by the plan (codador, 2026-11-02)

kept by the pointer

### X2.2 Relato: second (codador, 2026-11-03)

### X2.3 Relato: third (codador, 2026-11-04)

### X2.4 Relato: fourth (codador, 2026-11-05)
'''


# Docs38-B1: a four-backtick example holding tildes and a three-backtick block; a four-tilde block holding backticks, three
# tildes and a tilde run with an info string; a backtick line with a backtick in its info string, which is inline code. The headings
# inside them are code; only Y1.1/Y1.2/Y1.3 are sections.
NESTED = '''# Nested

## Y1. Item

### Y1.1 Relato: example of a review (codador, 2026-11-02)

````markdown
~~~~
```python
### 9.1 Parecer do exemplo (revisor, 2026-11-15)
inside the example one
```
### 9.2 Parecer do exemplo (revisor, 2026-11-15)
inside the example two
````

~~~~text
```
~~~~ an info string does not close
### 9.3 Parecer do exemplo (revisor, 2026-11-15)
~~~
inside the example three
~~~~

### Y1.2 Relato: second (codador, 2026-11-03)

second text
``` inline `code` is not a fence ```

### Y1.3 Relato: third (codador, 2026-11-04)

third text
'''

class Tree(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        root = self.folder.name
        for path in ('docs/history', 'docs/inbox', 'src', 'tools/docs-check'):
            os.makedirs(os.path.join(root, path))
        self.saved = (docs_check.ROOT, docs_check.DOCS, docs_check.BUDGETS, docs_check.INHERITED, docs_check.ARCHIVED)
        docs_check.ROOT = root
        docs_check.DOCS = os.path.join(root, 'docs')
        docs_check.BUDGETS = os.path.join(root, 'tools', 'docs-check', 'budgets.tsv')
        docs_check.INHERITED = os.path.join(root, 'tools', 'docs-check', 'inherited.txt')
        docs_check.ARCHIVED = os.path.join(root, 'tools', 'docs-check', 'archived.txt')
        self.put('AGENTS.md', 'rules\n')
        self.put('docs/README.md', 'index: `area.md` `plan.md`\n')
        self.put('docs/area.md', DOC)
        self.put('docs/plan.md', 'next: `area.md` X2.1\n')
        self.put('tools/docs-check/inherited.txt', 'Build.md\n')
        self.put('tools/docs-check/budgets.tsv', '# path\tKiB\tline\tfrom\ndocs/*.md\t4\t0\t1\n')

    def tearDown(self):
        docs_check.ROOT, docs_check.DOCS, docs_check.BUDGETS, docs_check.INHERITED, docs_check.ARCHIVED = self.saved
        self.folder.cleanup()

    def put(self, path, text):
        docs_check.write(os.path.join(docs_check.ROOT, path), text)

    def get(self, path):
        return docs_check.read(os.path.join(docs_check.ROOT, path))

    def run_quiet(self, function, *arguments):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = function(*arguments)
        return code, out.getvalue()

    def doc(self):
        return os.path.join(docs_check.DOCS, 'area.md')


class Parsing(Tree):
    def test_labels_kinds_and_fences(self):
        lines, heads = docs_check.parse(DOC)
        by_label = {head['label']: head for head in heads if head['label']}
        self.assertNotIn('X9.9', by_label)
        self.assertEqual(docs_check.kind_of(by_label['X1']), 'undated')
        self.assertEqual(docs_check.kind_of(by_label['X1.1']), 'design')
        self.assertEqual(docs_check.kind_of(by_label['X1.2']), 'transient')
        self.assertEqual(docs_check.kind_of(by_label['X1.3']), 'transient')
        # "pedido" inside the parenthesis says nothing about the kind of the section.
        self.assertEqual(docs_check.kind_of(by_label['X1.6']), 'dated')
        self.assertEqual(docs_check.group_of('X1.2'), 'X1')
        self.assertEqual(docs_check.label_of('25. Parecer do diff'), '25')
        self.assertEqual(docs_check.label_of('Parecer do diff'), '')

    def test_section_holds_its_fence(self):
        lines, heads = docs_check.parse(DOC)
        report = [head for head in heads if head['label'] == 'X1.2'][0]
        self.assertIn('### X9.9 Relato: inside a fence', ''.join(lines[report['start']:report['end']]))


class Plan(Tree):
    def decisions(self, **arguments):
        lines, heads, decisions = docs_check.plan(self.doc(), **arguments)
        return {heads[index]['label']: decision for index, decision in decisions.items()}

    def test_bulk_rule(self):
        got = self.decisions()
        self.assertEqual(got['X1.1'], (False, 'design'))
        self.assertEqual(got['X1.2'], (True, 'transient'))
        self.assertEqual(got['X1.3'], (True, 'transient'))
        self.assertEqual(got['X1.4'], (False, 'last two of its item'))
        self.assertEqual(got['X1.5'], (False, 'last two of its item'))
        self.assertEqual(got['X1.6'], (False, 'dated'))
        self.assertEqual(got['X2.1'], (False, 'pointed at'))
        self.assertEqual(got['X2.2'], (True, 'transient'))
        self.assertEqual(got['X2.3'], (False, 'last two of its item'))

    def test_keep_and_move_asked(self):
        got = self.decisions(keep=('X1.2',), move=('X1.6',))
        self.assertEqual(got['X1.2'], (False, 'asked'))
        self.assertEqual(got['X1.6'], (True, 'asked'))

    def test_apply_moves_text_unchanged(self):
        before = DOC.splitlines()
        code, out = self.run_quiet(docs_check.cmd_plan, self.doc(), True, (), (), 'note of the test')
        self.assertEqual(code, 0)
        after = self.get('docs/area.md').splitlines()
        record = self.get('docs/history/area-record.md').splitlines()
        self.assertIn('<!-- note of the test -->', record)
        self.assertNotIn('first report', after)
        self.assertIn('first report', record)
        self.assertIn('### X9.9 Relato: inside a fence (codador, 2026-11-02)', record)
        self.assertIn('second report', after)
        self.assertEqual(sorted(line for line in before if line.strip()),
                         sorted(line for line in after + record if line.strip()
                                and not line.startswith(('<!--', '# Registro de', 'Seções movidas'))))


class Archive(Tree):
    def test_moves_named_sections_and_appends(self):
        code, out = self.run_quiet(docs_check.cmd_archive, self.doc(), ['X1.4'], 'one')
        self.assertEqual(code, 0)
        code, out = self.run_quiet(docs_check.cmd_archive, self.doc(), ['X1.5'], 'two')
        self.assertEqual(code, 0)
        record = self.get('docs/history/area-record.md')
        self.assertLess(record.index('second report'), record.index('second review'))
        self.assertEqual(record.count('# Registro de'), 1)
        self.assertNotIn('second review', self.get('docs/area.md'))
        self.assertIn('a result, not a report', self.get('docs/area.md'))

    def test_unknown_label_changes_nothing(self):
        code, out = self.run_quiet(docs_check.cmd_archive, self.doc(), ['X1.4', 'X7.7'], 'note')
        self.assertEqual(code, 1)
        self.assertIn('X7.7', out)
        self.assertEqual(self.get('docs/area.md'), DOC)
        self.assertFalse(os.path.exists(os.path.join(docs_check.DOCS, 'history', 'area-record.md')))


class Fences(Tree):
    def setUp(self):
        super().setUp()
        self.put('docs/nested.md', NESTED)
        self.put('docs/README.md', 'index: `area.md` `plan.md` `nested.md`\n')

    def nested(self):
        return os.path.join(docs_check.DOCS, 'nested.md')

    def test_parse_keeps_example_headings_in_the_code(self):
        lines, heads = docs_check.parse(NESTED)
        self.assertEqual([head['label'] for head in heads if head['label']], ['Y1', 'Y1.1', 'Y1.2', 'Y1.3'])
        first = [head for head in heads if head['label'] == 'Y1.1'][0]
        body = ''.join(lines[first['start']:first['end']])
        for phrase in ('inside the example one', 'inside the example two', 'inside the example three'):
            self.assertIn(phrase, body)

    def test_plan_apply_leaves_the_example_whole(self):
        code, out = self.run_quiet(docs_check.cmd_plan, self.nested(), True, (), (), 'fences')
        self.assertEqual(code, 0)
        record = self.get('docs/history/nested-record.md')
        self.assertIn('### Y1.1 Relato: example of a review', record)
        # The example moves with its section, whole: every line of it, in order, and none in the live doc.
        start = NESTED.index('````markdown')
        example = NESTED[start:NESTED.index('~~~~\n\n### Y1.2') + 5]
        self.assertIn(example, record)
        self.assertNotIn('inside the example', self.get('docs/nested.md'))
        self.assertIn('third text', self.get('docs/nested.md'))

    def test_archive_refuses_a_heading_inside_the_example(self):
        code, out = self.run_quiet(docs_check.cmd_archive, self.nested(), ['9.1'], 'note')
        self.assertEqual(code, 1)
        self.assertEqual(self.get('docs/nested.md'), NESTED)

    def test_archive_moves_the_example_with_its_section(self):
        code, out = self.run_quiet(docs_check.cmd_archive, self.nested(), ['Y1.1'], 'note')
        self.assertEqual(code, 0)
        self.assertIn('inside the example two', self.get('docs/history/nested-record.md'))
        self.assertNotIn('````', self.get('docs/nested.md'))

    def test_check_does_not_resolve_a_citation_to_the_example(self):
        self.put('src/a.cpp', '// docs/nested.md 9.2\n// docs/nested.md Y1.2\n')
        code, out = self.run_quiet(docs_check.check)
        found = [line for line in out.splitlines() if line.startswith('PROBLEM')]
        self.assertEqual(code, 1)
        self.assertEqual(len(found), 1)
        self.assertIn('src/a.cpp:1: cites docs/nested.md 9.2', found[0])


class Check(Tree):
    def problems(self):
        code, out = self.run_quiet(docs_check.check)
        return code, [line for line in out.splitlines() if line.startswith('PROBLEM')]

    def test_clean_tree(self):
        self.assertEqual(self.problems(), (0, []))

    def test_size_budget(self):
        self.put('docs/area.md', DOC + 'x' * 4096)
        code, found = self.problems()
        self.assertEqual(code, 1)
        self.assertEqual(len(found), 1)
        self.assertIn('docs/area.md: 5 KiB, budget 4 KiB', found[0])

    def test_line_budget_from_a_line_on(self):
        self.put('docs/history/log.md', 'a' * 90 + '\n' + 'b' * 90 + '\n' + 'c' * 10 + '\n')
        self.put('tools/docs-check/budgets.tsv', 'docs/*.md\t4\t0\t1\ndocs/history/log.md\t0\t50\t2\n')
        code, found = self.problems()
        self.assertEqual(code, 1)
        self.assertEqual(found, ['PROBLEM: docs/history/log.md:2: line of 90 bytes, budget 50'])

    def test_doc_missing_from_the_index(self):
        self.put('docs/round-of-today.md', 'a new doc\n')
        code, found = self.problems()
        self.assertEqual(code, 1)
        self.assertEqual(len(found), 1)
        self.assertIn('docs/round-of-today.md: not listed in docs/README.md', found[0])

    def test_index_row_of_a_doc_that_is_gone(self):
        self.put('docs/README.md', 'index: `area.md` `plan.md` `gone.md` `area-record.md`\n## Inherited from Eden\n`Old.md`\n')
        self.put('docs/history/area-record.md', 'record\n')
        code, found = self.problems()
        self.assertEqual(code, 1)
        self.assertEqual(found, ['PROBLEM: docs/README.md: lists `gone.md`, which does not exist (the row leaves with the doc)'])

    def test_inherited_doc_needs_no_row(self):
        self.put('docs/Build.md', 'inherited\n')
        self.assertEqual(self.problems(), (0, []))

    def test_citations(self):
        self.put('src/a.cpp', '// docs/area.md X1.2 says why\n// see docs/gone.md 3.1\n// docs/area.md X8.1\n')
        code, found = self.problems()
        self.assertEqual(code, 1)
        self.assertEqual(len(found), 2)
        self.assertIn('src/a.cpp:2: cites docs/gone.md, which does not exist', found[0])
        self.assertIn('src/a.cpp:3: cites docs/area.md X8.1', found[1])

    def test_bold_paragraph_label_and_item_with_sections(self):
        self.put('docs/area.md', DOC + '\n**X3.1.4 Directed cases.** text\n')
        self.put('src/a.cpp', '// docs/area.md X3.1.4\n// docs/area.md X2\n// docs/area.md X2.9\n')
        code, found = self.problems()
        self.assertEqual(len(found), 1)
        self.assertIn('X2.9', found[0])

    def test_citation_resolves_through_the_record(self):
        self.put('src/a.cpp', '// docs/area.md X1.2 says why\n')
        self.run_quiet(docs_check.cmd_archive, self.doc(), ['X1.2'], 'note')
        self.assertNotIn('X1.2 Relato', self.get('docs/area.md'))
        self.assertEqual(self.problems(), (0, []))

    def test_citation_resolves_through_archive(self):
        os.makedirs(os.path.join(docs_check.DOCS, '_archive', 'history'), exist_ok=True)
        self.put('docs/_archive/old.md', '# Old\n\n## 7.1 Live section\n')
        self.put('docs/_archive/history/old-record.md', '# Record\n\n## 7.2 Moved section\n')
        self.put('src/a.cpp', '// docs/old.md 7.1\n// docs/old.md 7.2\n// docs/old.md 7.9\n')
        code, found = self.problems()
        self.assertEqual(code, 1)
        self.assertEqual(len(found), 1)
        self.assertIn('src/a.cpp:3: cites docs/old.md 7.9', found[0])

    def test_citation_resolves_through_archived_list(self):
        self.put('tools/docs-check/archived.txt', 'packed-old.md\n')
        self.put('src/a.cpp', '// docs/packed-old.md 10.1\n// docs/real-typo.md 1.0\n')
        code, found = self.problems()
        self.assertEqual(code, 1)
        self.assertEqual(len(found), 1)
        self.assertIn('src/a.cpp:2: cites docs/real-typo.md', found[0])

    def test_tighten_only_lowers(self):
        self.put('docs/big.md', 'y' * 9000)
        self.put('docs/README.md', 'index: `area.md` `plan.md` `big.md`\n')
        self.put('tools/docs-check/budgets.tsv', 'docs/*.md\t4\t0\t1\ndocs/big.md\t64\t0\t1\ndocs/area.md\t4\t0\t1\n')
        self.run_quiet(docs_check.tighten)
        rows = docs_check.budgets()
        self.assertEqual(rows['docs/big.md'][0], 12)
        self.assertEqual(rows['docs/area.md'][0], 4)
        self.put('docs/big.md', 'y' * 20000)
        self.run_quiet(docs_check.tighten)
        self.assertEqual(docs_check.budgets()['docs/big.md'][0], 12)


class Commits(unittest.TestCase):
    def test_limits(self):
        self.assertEqual(docs_check.commit_problems('[EMULATOR CODE] area: short', ''), [])
        self.assertEqual(len(docs_check.commit_problems('x' * 151, '')), 1)
        body = '\n'.join('line %d' % number for number in range(6))
        trailers = '\n\nCo-Authored-By: someone <a@b>\nClaude-Session: https://example\n'
        self.assertEqual(docs_check.commit_problems('subject', body + trailers), [])
        self.assertEqual(len(docs_check.commit_problems('subject', body + '\nline 7' + trailers)), 1)


if __name__ == '__main__':
    unittest.main()

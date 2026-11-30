#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests of stats_sites.py on small trees written here (docs/back-thread-split-plan.md 3.38: the guard of the probes that
run at every level). Usage: python3 -I tools/stats-sites/test_stats_sites.py"""
import os
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import stats_sites  # noqa: E402


class Tree:
    """A fake repository: src/ files and a table."""

    def __init__(self, files, table_rows=None):
        self.folder = tempfile.TemporaryDirectory()
        self.root = self.folder.name
        for relative, text in files.items():
            path = os.path.join(self.root, relative)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'w', encoding='utf-8') as handle:
                handle.write(text)
        self.table = os.path.join(self.root, 'enabled-sites.tsv')
        with open(self.table, 'w', encoding='utf-8') as handle:
            handle.write('file\tcount\treason\tsite\tnote\n')
            for row in table_rows or []:
                handle.write('\t'.join(row) + '\n')

    def check(self):
        return stats_sites.check(self.root, self.table)

    def close(self):
        self.folder.cleanup()


SOURCE = '''void F() {
    if (VideoCommon::BackStats::Enabled()) { // a basic counter
        Add(x, 1);
    }
    // BackStats::Enabled() in a comment is not a site
    const char* text = "BackStats::Enabled() // in a string";
    const VideoCommon::BackStats::ScopedSharedTime one{VideoCommon::BackStats::shared.clear};
    const VideoCommon::BackStats::ScopedSharedTime two{VideoCommon::BackStats::shared.sample_prepare,
                                                       Probes(Group::Queries, Level::Medium)};
    const VideoCommon::BackStats::ScopedSharedTime split{
        VideoCommon::BackStats::shared.front_pending_sleep};
    if (VideoCommon::BackStats::Enabled()) {
        Add(y, 1);
    }
}
'''


class StatsSites(unittest.TestCase):
    def test_the_sites_of_a_file(self):
        sites = stats_sites.sites_of('src/a.cpp', SOURCE)
        self.assertEqual(sites.count('if (VideoCommon::BackStats::Enabled()) {'), 2)
        # The string literal holds the text but the line is not a site; neither is the comment.
        self.assertEqual(len([s for s in sites if 'text' in s]), 1)
        self.assertIn('const VideoCommon::BackStats::ScopedSharedTime one{VideoCommon::BackStats::shared.clear};', sites)
        # A timer with its gate is not a site; one over two lines without it is.
        self.assertFalse(any('two{' in s for s in sites))
        self.assertIn('const VideoCommon::BackStats::ScopedSharedTime split{', sites)
        self.assertEqual(len(sites), 5)

    def test_a_bare_enabled_counts_in_the_header_only(self):
        header = 'inline bool Enabled() {\n    return mode != 0;\n}\nvoid G() {\n    if (Enabled()) {\n    }\n}\n'
        self.assertEqual(stats_sites.sites_of('src/video_core/back_thread_stats.h', header), ['if (Enabled()) {'])
        self.assertEqual(stats_sites.sites_of('src/video_core/other.h', header), [])

    def test_a_table_that_matches_passes_and_the_tests_folder_is_left_out(self):
        tree = Tree({'src/video_core/a.cpp': 'if (BackStats::Enabled()) {\n}\n',
                     'src/tests/b.cpp': 'if (BackStats::Enabled()) {\n}\n'},
                    [('src/video_core/a.cpp', '1', 'basic-line', 'if (BackStats::Enabled()) {', '')])
        try:
            self.assertEqual(tree.check(), [])
        finally:
            tree.close()

    def test_a_new_site_fails(self):
        tree = Tree({'src/video_core/a.cpp': 'if (BackStats::Enabled()) {\n}\nconst bool s = BackStats::Enabled();\n'},
                    [('src/video_core/a.cpp', '1', 'basic-line', 'if (BackStats::Enabled()) {', '')])
        try:
            problems = tree.check()
            self.assertEqual(len(problems), 1)
            self.assertIn('a site at every level not in the table', problems[0])
            self.assertIn('const bool s = BackStats::Enabled();', problems[0])
        finally:
            tree.close()

    def test_a_second_equal_line_fails_by_its_count(self):
        tree = Tree({'src/video_core/a.cpp': 'if (BackStats::Enabled()) {\n}\nif (BackStats::Enabled()) {\n}\n'},
                    [('src/video_core/a.cpp', '1', 'basic-line', 'if (BackStats::Enabled()) {', '')])
        try:
            problems = tree.check()
            self.assertEqual(len(problems), 1)
            self.assertIn('2 sites, the table says 1', problems[0])
        finally:
            tree.close()

    def test_a_row_whose_site_is_gone_fails(self):
        tree = Tree({'src/video_core/a.cpp': 'if (BackStats::Probes(G, L)) {\n}\n'},
                    [('src/video_core/a.cpp', '1', 'basic-line', 'if (BackStats::Enabled()) {', '')])
        try:
            problems = tree.check()
            self.assertEqual(len(problems), 1)
            self.assertIn('names a site that is gone', problems[0])
        finally:
            tree.close()

    def test_a_reason_outside_the_list_fails(self):
        for reason, good in (('basic-line+alarm', True), ('?', False), ('', False), ('alarm+cheap', False)):
            tree = Tree({'src/video_core/a.cpp': 'if (BackStats::Enabled()) {\n}\n'},
                        [('src/video_core/a.cpp', '1', reason, 'if (BackStats::Enabled()) {', '')])
            try:
                self.assertEqual(tree.check() == [], good, reason)
            finally:
                tree.close()

    def test_write_keeps_the_reasons_and_marks_new_rows(self):
        tree = Tree({'src/video_core/a.cpp': 'if (BackStats::Enabled()) {\n}\nconst bool s = BackStats::Enabled();\n'},
                    [('src/video_core/a.cpp', '1', 'alarm', 'if (BackStats::Enabled()) {', 'kept')])
        try:
            stats_sites.write(tree.root, tree.table)
            rows = stats_sites.read_table(tree.table)
            self.assertEqual(rows[('src/video_core/a.cpp', 'if (BackStats::Enabled()) {')], (1, 'alarm', 'kept'))
            self.assertEqual(rows[('src/video_core/a.cpp', 'const bool s = BackStats::Enabled();')][1], '?')
            self.assertEqual(len(tree.check()), 1) # "?" is not a reason
        finally:
            tree.close()

    def test_the_repository_agrees_with_its_table(self):
        self.assertEqual(stats_sites.check(), [])


if __name__ == '__main__':
    unittest.main()

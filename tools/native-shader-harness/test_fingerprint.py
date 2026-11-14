#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Self-check of fingerprint.py's comparisons (docs/architecture-plan.md 12.6, R1 and R4): check-modules compares the
module column only, and check still sees a report that changed. Synthetic headers and program tables, no run.

Run: python3 -I tools/native-shader-harness/test_fingerprint.py
"""
import contextlib
import io
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fingerprint  # noqa: E402

HEADER = {'translation_revision': '7', 'vulkan_cache_version': '46', 'archive_manifest_sha256': 'aa',
          'host_facts': 'facts bb', 'catch_totals': 'test cases: 3', 'programs': '3', 'digest': 'cc'}
OLD = {'a_cs': '1111 2222', 'b_fs': '3333 4444', 'c_vs': '- -'}


def run(header, programs, old_header=HEADER, old_programs=OLD):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        code = fingerprint.check_modules(header, programs, old_header, old_programs)
    return code, out.getvalue()


class ModulesOnly(unittest.TestCase):
    def test_report_lines_that_changed_are_not_compared(self):
        new = {'a_cs': '1111 9999', 'b_fs': '3333 8888', 'c_vs': '- -'}
        code, text = run(dict(HEADER, digest='dd'), new)
        self.assertEqual(code, 0, text)
        self.assertIn('OK, 2 modules identical over 3 programs', text)
        # The full comparison sees them.
        self.assertEqual(len(fingerprint.differences(OLD, new)), 2)
        self.assertEqual(fingerprint.differences(OLD, new, modules_only=True), [])

    def test_a_module_that_changed_fails_naming_it(self):
        code, text = run(HEADER, {'a_cs': '1111 2222', 'b_fs': '5555 4444', 'c_vs': '- -'})
        self.assertEqual(code, 1, text)
        self.assertIn('b_fs: module (3333 4444 -> 5555 4444)', text)
        self.assertNotIn('a_cs', text)

    def test_a_module_that_appears_or_disappears_fails(self):
        code, text = run(HEADER, {'a_cs': '- 2222', 'b_fs': '3333 4444', 'c_vs': '6666 7777'})
        self.assertEqual(code, 1, text)
        self.assertIn('a_cs: module', text)
        self.assertIn('c_vs: module', text)

    def test_a_program_added_or_removed_fails(self):
        code, text = run(HEADER, {'a_cs': '1111 2222', 'b_fs': '3333 4444'})
        self.assertEqual(code, 1, text)
        self.assertIn('c_vs: removed', text)

    def test_other_case_totals_fail(self):
        code, text = run(dict(HEADER, catch_totals='test cases: 4'), dict(OLD))
        self.assertEqual(code, 1, text)
        self.assertIn('case totals', text)

    def test_another_archive_or_facts_is_stale(self):
        for key in ('archive_manifest_sha256', 'host_facts'):
            code, text = run(dict(HEADER, **{key: 'zz'}), dict(OLD))
            self.assertEqual(code, 2, text)
            self.assertIn('STALE', text)


if __name__ == '__main__':
    unittest.main()

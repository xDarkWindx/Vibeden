#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check for D2 (docs/ocarina-walk-design.md 12): see work-mutants.py. Needs Catch2 3 and Python 3.
#
# Usage: sh tools/frame-stats-harness/work-mutants.sh [mutation-name...]
# Env:   WORK_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/frame-stats-work-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/work-mutants.py" "$@"

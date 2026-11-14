#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check for docs/speed-round.md V7.2 item 3: see compaction-mutants.py. Needs Catch2 3 and Python 3.
#
# Usage: sh tools/frame-stats-harness/compaction-mutants.sh [--controls | mutation-name...]
# Env:   COMPACTION_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/compaction-mutants)
#        CXX                     compiler (default g++)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/compaction-mutants.py" "$@"

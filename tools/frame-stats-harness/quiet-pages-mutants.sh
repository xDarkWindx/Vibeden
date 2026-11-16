#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check for docs/draw-path-plan.md 20.1 (video_core/quiet_pages.h): see quiet-pages-mutants.py.
# Needs Catch2 3 and Python 3.
#
# Usage: sh tools/frame-stats-harness/quiet-pages-mutants.sh [mutation-name...]
# Env:   QUIET_PAGES_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/quiet-pages-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/quiet-pages-mutants.py" "$@"

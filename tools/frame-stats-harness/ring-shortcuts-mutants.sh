#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check for docs/draw-path-plan.md 23 (video_core/ring_shortcuts.h): see ring-shortcuts-mutants.py.
# Needs Catch2 3 and Python 3.
#
# Usage: sh tools/frame-stats-harness/ring-shortcuts-mutants.sh [mutation-name...]
# Env:   RING_SHORTCUTS_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/ring-shortcuts-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/ring-shortcuts-mutants.py" "$@"

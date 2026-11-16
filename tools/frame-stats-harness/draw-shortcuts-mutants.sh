#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check for docs/draw-path-plan.md 18.2 (video_core/draw_shortcuts.h): see draw-shortcuts-mutants.py.
# Needs Catch2 3 and Python 3.
#
# Usage: sh tools/frame-stats-harness/draw-shortcuts-mutants.sh [mutation-name...]
# Env:   DRAW_SHORTCUTS_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/draw-shortcuts-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/draw-shortcuts-mutants.py" "$@"

#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check for docs/draw-path-plan.md 24 (video_core/draw_sides.h): see draw-sides-mutants.py.
# Needs Catch2 3 and Python 3.
#
# Usage: sh tools/frame-stats-harness/draw-sides-mutants.sh [mutation-name...]
# Env:   DRAW_SIDES_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/draw-sides-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/draw-sides-mutants.py" "$@"

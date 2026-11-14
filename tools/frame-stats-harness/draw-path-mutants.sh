#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check for docs/speed-round.md V10.3 (video_core/draw_path_stats.h): see draw-path-mutants.py.
# Needs Catch2 3 and Python 3.
#
# Usage: sh tools/frame-stats-harness/draw-path-mutants.sh [mutation-name...]
# Env:   DRAW_PATH_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/draw-path-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/draw-path-mutants.py" "$@"

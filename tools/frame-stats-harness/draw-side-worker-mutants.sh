#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
# Usage: sh tools/frame-stats-harness/draw-side-worker-mutants.sh [mutation-name...]
# Env:   DRAW_SIDE_WORKER_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/draw-side-worker-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/draw-side-worker-mutants.py" "$@"

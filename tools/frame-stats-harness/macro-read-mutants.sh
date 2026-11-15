#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check for docs/draw-path-plan.md 14.1 (video_core/macro_read_sim.h): see macro-read-mutants.py.
# Needs Catch2 3 and Python 3.
#
# Usage: sh tools/frame-stats-harness/macro-read-mutants.sh [mutation-name...]
# Env:   MACRO_READ_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/macro-read-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/macro-read-mutants.py" "$@"

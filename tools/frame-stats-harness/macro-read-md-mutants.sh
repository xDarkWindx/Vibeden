#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
# Mutation check for docs/draw-path-plan.md 14.3 (video_core/macro_read_md.h, the Tracker in macro_read_sim.h): see macro-read-md-mutants.py.
# Usage: sh tools/frame-stats-harness/macro-read-md-mutants.sh [mutation-name...]
# Env:   MACRO_READ_MD_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/macro-read-md-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/macro-read-md-mutants.py" "$@"

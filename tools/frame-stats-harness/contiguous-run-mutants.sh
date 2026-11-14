#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check for docs/speed-round.md V8.3 (video_core/contiguous_run_cache.h): see contiguous-run-mutants.py.
# Needs Catch2 3 and Python 3.
#
# Usage: sh tools/frame-stats-harness/contiguous-run-mutants.sh [mutation-name...]
# Env:   CONTIGUOUS_RUN_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/contiguous-run-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/contiguous-run-mutants.py" "$@"

#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check for docs/draw-path-plan.md 13 (video_core/gpu_wait_origins.h): see gpu-wait-mutants.py.
# Needs Catch2 3 and Python 3.
#
# Usage: sh tools/frame-stats-harness/gpu-wait-mutants.sh [mutation-name...]
# Env:   GPU_WAIT_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/gpu-wait-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/gpu-wait-mutants.py" "$@"

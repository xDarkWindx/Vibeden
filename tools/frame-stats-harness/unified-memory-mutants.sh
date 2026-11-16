#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check for docs/unified-memory-plan.md 4.2 (video_core/unified_memory_eligibility.h): see
# unified-memory-mutants.py. Needs Catch2 3 and Python 3.
#
# Usage: sh tools/frame-stats-harness/unified-memory-mutants.sh [mutation-name...]
# Env:   UM_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/unified-memory-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/unified-memory-mutants.py" "$@"

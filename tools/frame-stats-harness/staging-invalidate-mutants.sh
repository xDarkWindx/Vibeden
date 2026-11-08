#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check for inventory 7.7.5/7.7.7: see staging-invalidate-mutants.py. Needs Catch2 3 and Python 3.
#
# Usage: sh tools/frame-stats-harness/staging-invalidate-mutants.sh [--controls | mutation-name...]
# Env:   STAGING_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/staging-invalidate-mutants)
#        CXX                  compiler (default g++)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/staging-invalidate-mutants.py" "$@"

#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
# Usage: sh tools/frame-stats-harness/render-view-mutants.sh [mutation-name...]
# Env:   RENDER_VIEW_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/render-view-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/render-view-mutants.py" "$@"
